// SPDX-License-Identifier: MIT
#include "OverviewEffect.h"

#include <core/output.h>
#include <effect/effecthandler.h>
#include <effect/effectwindow.h>
#include <input.h>
#include <input_event.h>
#include <pointer_input.h>
#include <virtualdesktops.h>
#include <window.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QTimer>
#include <QUuid>
#include <QVariantAnimation>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <limits>

namespace KWin
{

namespace
{
constexpr int kFingers = 3;
constexpr qreal kOpenScale = 0.94;        // pinch in this far to show the current desktop
constexpr qreal kAllDesktopsScale = 0.78; // further pinch-in shows every desktop
constexpr qreal kBackToDesktopScale = 0.84; // hysteresis when relaxing
constexpr qreal kMonocleScale = 1.03;     // pinch out (outside the overview) toggles monocle
constexpr qreal kMoveStep = 36.0;
constexpr qreal kQuickSwitchProgress = 0.84;
constexpr int kAnimationMs = 220;

QRectF screenRectOf(LogicalOutput *screen)
{
    return screen ? QRectF(screen->geometry()) : QRectF();
}

bool nearlySameRect(const QRectF &a, const QRectF &b)
{
    return std::abs(a.x() - b.x()) < 4 && std::abs(a.y() - b.y()) < 4 &&
        std::abs(a.width() - b.width()) < 4 && std::abs(a.height() - b.height()) < 4;
}

// Monocle keeps every window at the same full-screen geometry. For the
// overview we give each one a slot inside `area`, so the stack becomes a
// spatial structure that the gesture can traverse.
QVector<QRectF> monocleRects(int count, const QRectF &area, qreal gap)
{
    QVector<QRectF> rects;
    if (count <= 0) {
        return rects;
    }
    const int columns = count <= 3 ? count : (count <= 4 ? 2 : 3);
    const int rows = (count + columns - 1) / columns;
    const qreal cellWidth = (area.width() - (columns - 1) * gap) / columns;
    const qreal cellHeight = (area.height() - (rows - 1) * gap) / rows;
    for (int i = 0; i < count; ++i) {
        const int column = i % columns;
        const int row = i / columns;
        rects.append(QRectF(area.x() + column * (cellWidth + gap),
                            area.y() + row * (cellHeight + gap),
                            cellWidth, cellHeight));
    }
    return rects;
}
}

FoloniumOverviewEffect::FoloniumOverviewEffect()
{
    setViewCachingEnabled(true);
    setSource(QUrl(QStringLiteral("qrc:/folonium/overview/qml/Main.qml")));
    input()->installInputEventSpy(this);

    m_animation = new QVariantAnimation(this);
    m_animation->setDuration(kAnimationMs);
    m_animation->setEasingCurve(QEasingCurve::InOutCubic);
    connect(m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_progress = value.toReal();
        Q_EMIT progressChanged();
        Q_EMIT zoomChanged();
        effects->addRepaintFull();
    });
    connect(m_animation, &QVariantAnimation::finished, this, [this]() {
        animationFinished();
    });

    connect(effects, &EffectsHandler::windowClosed, this, [this](EffectWindow *window) {
        if (window && window->internalId().toString() == m_selectedId) {
            m_selectedId.clear();
            Q_EMIT selectedChanged();
        }
        if (m_open) {
            rebuildLayout();
        }
    });
    connect(effects, &EffectsHandler::windowAdded, this, [this](EffectWindow *) {
        if (m_open) {
            rebuildLayout();
        }
    });
    connect(effects, &EffectsHandler::screenLockingChanged, this, [this](bool locked) {
        if (locked) {
            m_gesture = false;
            m_monocleGesture = false;
            m_open = false;
            m_animation->stop();
            m_progress = 0;
            Q_EMIT progressChanged();
            Q_EMIT zoomChanged();
            setRunning(false);
        }
    });
}

FoloniumOverviewEffect::~FoloniumOverviewEffect()
{
    input()->uninstallInputEventSpy(this);
}

bool FoloniumOverviewEffect::supported()
{
    return true;
}

void FoloniumOverviewEffect::reconfigure(ReconfigureFlags)
{
}

int FoloniumOverviewEffect::requestedEffectChainPosition() const
{
    return 95;
}

qreal FoloniumOverviewEffect::zoom() const
{
    // Level 1 stays large; level 2 is already laid out into desktop cells.
    const qreal target = m_level >= 2 ? 1.0 : 0.88;
    return 1.0 + (target - 1.0) * std::clamp(m_progress, 0.0, 1.0);
}

void FoloniumOverviewEffect::pinchGestureBegin(PointerPinchGestureBeginEvent *event)
{
    if (event->fingerCount != kFingers || effects->isScreenLocked()) {
        return;
    }
    m_gesture = true;
    m_monocleGesture = false;
    m_move = QPointF();
    if (isRunning()) {
        m_open = true;
        startProgress(1.0);
    }
}

void FoloniumOverviewEffect::pinchGestureUpdate(PointerPinchGestureUpdateEvent *event)
{
    if (!m_gesture || m_monocleGesture) {
        return;
    }
    if (!m_open) {
        if (event->scale < kOpenScale) {
            startOverview();
        } else if (event->scale > kMonocleScale) {
            m_monocleGesture = true;
        }
        return;
    }

    // Continuing to pinch in moves from one desktop to every desktop; relaxing
    // a little returns to the single-desktop level.
    if (event->scale < kAllDesktopsScale) {
        setLevel(2);
    } else if (event->scale > kBackToDesktopScale) {
        setLevel(1);
    }

    m_move += event->delta;
    if (std::hypot(m_move.x(), m_move.y()) < kMoveStep) {
        return;
    }
    int dx = 0;
    int dy = 0;
    if (std::abs(m_move.x()) >= std::abs(m_move.y())) {
        dx = m_move.x() < 0 ? -1 : 1;
    } else {
        dy = m_move.y() < 0 ? -1 : 1;
    }
    m_move = QPointF();

    if (m_quickSwitch) {
        quickStep(dx, dy);
        return;
    }
    // A swipe while the overview is still opening is a quick switch, not a
    // request to show every desktop. Once it has settled, movement navigates
    // the overview normally.
    if (m_level == 1 && m_progress < kQuickSwitchProgress) {
        enterQuickSwitch();
        quickStep(dx, dy);
        return;
    }
    selectNeighbour(dx, dy);
}

void FoloniumOverviewEffect::pinchGestureEnd(PointerPinchGestureEndEvent *)
{
    if (!m_gesture) {
        return;
    }
    const bool monocle = m_monocleGesture;
    m_gesture = false;
    m_monocleGesture = false;
    m_move = QPointF();
    if (m_open) {
        closeOverview(true);
    } else if (monocle) {
        toggleMonocleUnderCursor();
    }
}

void FoloniumOverviewEffect::pinchGestureCancelled(PointerPinchGestureCancelEvent *)
{
    if (!m_gesture) {
        return;
    }
    m_gesture = false;
    m_monocleGesture = false;
    m_move = QPointF();
    if (m_open) {
        closeOverview(false);
    }
}

void FoloniumOverviewEffect::startOverview()
{
    if (m_open) {
        return;
    }
    m_quickSwitch = false;
    m_quickNeighbours.clear();
    Q_EMIT quickSwitchChanged();
    m_level = 1;
    Q_EMIT levelChanged();
    rebuildLayout();
    if (m_rects.isEmpty()) {
        m_level = 0;
        Q_EMIT levelChanged();
        return;
    }

    const QString active = effects->activeWindow() ? effects->activeWindow()->internalId().toString() : QString();
    m_selectedId = m_rects.contains(active) ? active : m_rects.constBegin().key();
    Q_EMIT selectedChanged();

    m_commitOnClose = false;
    if (effects->activeFullScreenEffect() && effects->activeFullScreenEffect() != this) {
        effects->setActiveFullScreenEffect(nullptr);
    }
    m_open = true;
    setRunning(true);
    if (!isRunning()) {
        m_open = false;
        m_level = 0;
        Q_EMIT levelChanged();
        return;
    }
    startProgress(1.0);
    effects->addRepaintFull();
}

void FoloniumOverviewEffect::closeOverview(bool commit)
{
    if (!m_open) {
        return;
    }
    m_open = false;
    m_commitOnClose = commit;
    startProgress(0.0);
}

void FoloniumOverviewEffect::startProgress(qreal target)
{
    m_animation->stop();
    m_animation->setStartValue(m_progress);
    m_animation->setEndValue(std::clamp(target, 0.0, 1.0));
    m_animation->start();
}

void FoloniumOverviewEffect::setLevel(int level)
{
    if (m_level == level) {
        return;
    }
    m_level = level;
    m_move = QPointF();
    Q_EMIT levelChanged();
    Q_EMIT zoomChanged();
    rebuildLayout();
    if (!m_rects.contains(m_selectedId)) {
        const QString active = effects->activeWindow() ? effects->activeWindow()->internalId().toString() : QString();
        m_selectedId = m_rects.contains(active) ? active : (m_rects.isEmpty() ? QString() : m_rects.constBegin().key());
        Q_EMIT selectedChanged();
    }
    effects->addRepaintFull();
}

void FoloniumOverviewEffect::animationFinished()
{
    if (m_progress >= 0.999) {
        m_progress = 1.0;
        Q_EMIT progressChanged();
        Q_EMIT zoomChanged();
        return;
    }
    if (m_progress <= 0.001) {
        m_progress = 0.0;
        Q_EMIT progressChanged();
        Q_EMIT zoomChanged();
        if (m_commitOnClose && !m_selectedId.isEmpty()) {
            if (EffectWindow *window = effects->findWindow(QUuid(m_selectedId))) {
                if (window->isMinimized()) {
                    window->setMinimized(false);
                }
                effects->activateWindow(window);
                warpToWindow(window);
            }
        }
        m_commitOnClose = false;
        m_quickSwitch = false;
        m_quickNeighbours.clear();
        Q_EMIT quickSwitchChanged();
        setRunning(false);
        m_level = 0;
        Q_EMIT levelChanged();
        m_layout.clear();
        m_desktopCells.clear();
        m_rects.clear();
        m_selectedId.clear();
        Q_EMIT layoutChanged();
        Q_EMIT selectedChanged();
    }
}

bool FoloniumOverviewEffect::eligible(EffectWindow *window) const
{
    if (!window || window->isDeleted() || !window->isVisible() || window->isMinimized()) {
        return false;
    }
    if (!window->isOnCurrentActivity()) {
        return false;
    }
    if (window->isFullScreen() || window->isNotification() || window->isOnScreenDisplay() || window->isSpecialWindow()) {
        return false;
    }
    if (!window->isNormalWindow() && !window->isDialog()) {
        return false;
    }
    const LogicalOutput *activeScreen = effects->activeScreen();
    const LogicalOutput *windowScreen = window->screen();
    if (activeScreen && windowScreen && activeScreen != windowScreen) {
        return false;
    }
    return true;
}

QRectF FoloniumOverviewEffect::rectFor(EffectWindow *window) const
{
    if (Window *kwinWindow = window->window()) {
        if (kwinWindow->maximizeMode() != MaximizeRestore) {
            const RectF restore = kwinWindow->geometryRestore();
            if (restore.width() > 1 && restore.height() > 1) {
                return restore;
            }
        }
    }
    return window->frameGeometry();
}

VirtualDesktop *FoloniumOverviewEffect::desktopFor(EffectWindow *window, const QList<VirtualDesktop *> &desktops) const
{
    if (window->isOnAllDesktops() || window->desktops().isEmpty()) {
        return effects->currentDesktop();
    }
    VirtualDesktop *desktop = window->desktops().first();
    return desktops.contains(desktop) ? desktop : nullptr;
}

void FoloniumOverviewEffect::rebuildLayout()
{
    const LogicalOutput *activeScreen = effects->activeScreen();
    if (!activeScreen) {
        m_layout.clear();
        m_desktopCells.clear();
        m_rects.clear();
        Q_EMIT layoutChanged();
        return;
    }
    const QRectF screen = screenRectOf(const_cast<LogicalOutput *>(activeScreen));
    const QList<VirtualDesktop *> desktops = effects->desktops();
    VirtualDesktop *current = effects->currentDesktop();

    QHash<VirtualDesktop *, QList<EffectWindow *>> grouped;
    for (EffectWindow *window : effects->stackingOrder()) {
        if (!eligible(window)) {
            continue;
        }
        VirtualDesktop *desktop = desktopFor(window, desktops);
        if (!desktop) {
            continue;
        }
        if (m_level <= 1 && desktop != current) {
            continue;
        }
        grouped[desktop].append(window);
    }

    QVariantMap layout;
    QVariantMap cells;
    QHash<QString, QRectF> rects;

    if (m_level >= 2) {
        const int count = desktops.size();
        const int columns = count <= 2 ? std::max(1, count) : (count <= 4 ? 2 : 3);
        const int rows = (count + columns - 1) / columns;
        const qreal gap = 18.0;
        const qreal availableW = screen.width() * 0.92;
        const qreal availableH = screen.height() * 0.86;
        qreal cellW = std::min(availableW / std::max(1, columns),
                               availableH / std::max(1, rows) * screen.width() / screen.height());
        cellW = std::min(cellW, screen.width() * 0.46);
        const qreal cellH = cellW * screen.height() / screen.width();
        const qreal totalW = columns * cellW + (columns - 1) * gap;
        const qreal totalH = rows * cellH + (rows - 1) * gap;
        const qreal startX = screen.x() + (screen.width() - totalW) / 2;
        const qreal startY = screen.y() + (screen.height() - totalH) / 2;

        for (int i = 0; i < desktops.size(); ++i) {
            VirtualDesktop *desktop = desktops[i];
            const int column = i % columns;
            const int row = i / columns;
            const QRectF cell(startX + column * (cellW + gap),
                              startY + row * (cellH + gap),
                              cellW, cellH);
            cells.insert(desktop->id(), QVariantList{cell.x(), cell.y(), cell.width(), cell.height()});

            const QList<EffectWindow *> windows = grouped.value(desktop);
            if (windows.isEmpty()) {
                continue;
            }
            QVector<QRectF> source;
            bool monocle = windows.size() > 1;
            const QRectF first = rectFor(windows.first());
            for (EffectWindow *window : windows) {
                const QRectF rect = rectFor(window);
                if (!nearlySameRect(first, rect) || rect.width() < screen.width() * 0.7 ||
                        rect.height() < screen.height() * 0.7) {
                    monocle = false;
                    break;
                }
            }
            if (monocle) {
                source = monocleRects(windows.size(), screen, 12.0);
            } else {
                for (EffectWindow *window : windows) {
                    source.append(rectFor(window));
                }
            }
            const qreal scale = cell.width() / screen.width();
            for (int w = 0; w < windows.size() && w < source.size(); ++w) {
                const QRectF r = source[w];
                const QRectF mapped(cell.x() + (r.x() - screen.x()) * scale,
                                    cell.y() + (r.y() - screen.y()) * scale,
                                    r.width() * scale, r.height() * scale);
                const QString id = windows[w]->internalId().toString();
                layout.insert(id, QVariantList{mapped.x(), mapped.y(), mapped.width(), mapped.height()});
                rects.insert(id, mapped);
            }
        }
    } else {
        const QList<EffectWindow *> windows = grouped.value(current);
        if (!windows.isEmpty()) {
            bool monocle = windows.size() > 1;
            const QRectF first = rectFor(windows.first());
            for (EffectWindow *window : windows) {
                const QRectF rect = rectFor(window);
                if (!nearlySameRect(first, rect) || rect.width() < screen.width() * 0.7 ||
                        rect.height() < screen.height() * 0.7) {
                    monocle = false;
                    break;
                }
            }
            QVector<QRectF> source;
            if (monocle) {
                const QRectF area(screen.x() + screen.width() * 0.05,
                                  screen.y() + screen.height() * 0.08,
                                  screen.width() * 0.90,
                                  screen.height() * 0.84);
                source = monocleRects(windows.size(), area, 12.0);
            } else {
                for (EffectWindow *window : windows) {
                    source.append(rectFor(window));
                }
            }
            for (int w = 0; w < windows.size() && w < source.size(); ++w) {
                const QRectF r = source[w];
                const QString id = windows[w]->internalId().toString();
                layout.insert(id, QVariantList{r.x(), r.y(), r.width(), r.height()});
                rects.insert(id, r);
            }
        }
    }

    m_layout = layout;
    m_desktopCells = cells;
    m_rects = rects;
    Q_EMIT layoutChanged();
}

void FoloniumOverviewEffect::selectNeighbour(int dx, int dy)
{
    const QString best = neighbourId(dx, dy);
    if (!best.isEmpty()) {
        setSelected(best);
    }
}

QString FoloniumOverviewEffect::neighbourId(int dx, int dy) const
{
    if (m_rects.isEmpty()) {
        return QString();
    }
    QString from = m_selectedId;
    if (!m_rects.contains(from)) {
        const QString active = effects->activeWindow() ? effects->activeWindow()->internalId().toString() : QString();
        from = m_rects.contains(active) ? active : m_rects.constBegin().key();
    }
    const QPointF current = m_rects.value(from).center();
    QString best;
    qreal bestScore = std::numeric_limits<qreal>::max();
    for (auto it = m_rects.cbegin(); it != m_rects.cend(); ++it) {
        if (it.key() == from) {
            continue;
        }
        const QPointF centre = it.value().center();
        const qreal primary = dx != 0
            ? (centre.x() - current.x()) * dx
            : (centre.y() - current.y()) * dy;
        if (primary <= 1.0) {
            continue;
        }
        const qreal secondary = dx != 0
            ? std::abs(centre.y() - current.y())
            : std::abs(centre.x() - current.x());
        const qreal score = primary + 0.5 * secondary;
        if (score < bestScore) {
            bestScore = score;
            best = it.key();
        }
    }
    return best;
}

void FoloniumOverviewEffect::refreshQuickNeighbours()
{
    m_quickNeighbours.clear();
    if (!m_quickSwitch) {
        return;
    }
    const auto add = [this](const QString &direction, int dx, int dy) {
        const QString id = neighbourId(dx, dy);
        if (id.isEmpty()) {
            return;
        }
        EffectWindow *window = effects->findWindow(QUuid(id));
        if (!window) {
            return;
        }
        int desktop = 0;
        if (!window->desktops().isEmpty() && window->desktops().first()) {
            desktop = window->desktops().first()->x11DesktopNumber();
        }
        QVariantMap info;
        info.insert(QStringLiteral("title"), window->caption());
        info.insert(QStringLiteral("desktop"), desktop);
        m_quickNeighbours.insert(direction, info);
    };
    add(QStringLiteral("up"), 0, -1);
    add(QStringLiteral("down"), 0, 1);
    add(QStringLiteral("left"), -1, 0);
    add(QStringLiteral("right"), 1, 0);
}

void FoloniumOverviewEffect::enterQuickSwitch()
{
    if (m_quickSwitch) {
        return;
    }
    m_quickSwitch = true;
    Q_EMIT quickSwitchChanged();

    // The quick card is one window, but intent is spatial: use the all-desktop
    // layout to decide which window lies up/left/right/down from the current
    // one. The QML quick view hides the desktop cells.
    setLevel(2);

    const QString active = effects->activeWindow() ? effects->activeWindow()->internalId().toString() : QString();
    m_selectedId = m_rects.contains(active) ? active : (m_rects.isEmpty() ? QString() : m_rects.constBegin().key());
    refreshQuickNeighbours();
    Q_EMIT selectedChanged();
    effects->addRepaintFull();
}

void FoloniumOverviewEffect::quickStep(int dx, int dy)
{
    const QString best = neighbourId(dx, dy);
    if (!best.isEmpty()) {
        setSelected(best);
    } else {
        // At an edge: refresh so the hints still describe the available
        // directions, but do not wrap to an unrelated corner window.
        refreshQuickNeighbours();
        Q_EMIT selectedChanged();
    }
}

void FoloniumOverviewEffect::setSelected(const QString &id)
{
    if (m_selectedId == id) {
        return;
    }
    m_selectedId = id;
    refreshQuickNeighbours();
    Q_EMIT selectedChanged();
    effects->addRepaintFull();
}

void FoloniumOverviewEffect::warpToWindow(EffectWindow *window)
{
    if (!window || !input() || !input()->pointer()) {
        return;
    }
    input()->pointer()->warp(rectFor(window).center());
}

void FoloniumOverviewEffect::toggleMonocleUnderCursor()
{
    const QPointF cursor = effects->cursorPos();
    EffectWindow *target = nullptr;
    const auto stack = effects->stackingOrder();
    for (auto it = stack.crbegin(); it != stack.crend(); ++it) {
        EffectWindow *window = *it;
        if (!eligible(window) || !window->isOnCurrentDesktop()) {
            continue;
        }
        if (window->frameGeometry().contains(cursor)) {
            target = window;
            break;
        }
    }
    if (!target) {
        target = effects->activeWindow();
    }
    if (target) {
        effects->activateWindow(target);
    }
    // The tiling script owns the monocle flag. Focus the window first, then
    // invoke its existing shortcut so the active display is the right one.
    QTimer::singleShot(40, this, []() {
        QDBusMessage message = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.kglobalaccel"),
            QStringLiteral("/component/kwin"),
            QStringLiteral("org.kde.kglobalaccel.Component"),
            QStringLiteral("invokeShortcut"));
        message << QStringLiteral("FoloniumToggleMonocle");
        QDBusConnection::sessionBus().asyncCall(message);
    });
}

}
