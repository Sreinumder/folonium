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
constexpr qreal kOpenScale = 0.94;           // pinch in this far to show the current desktop
constexpr qreal kAllDesktopsScale = 0.78;    // further pinch-in shows every populated desktop
constexpr qreal kBackToDesktopScale = 0.84;  // hysteresis when relaxing
constexpr qreal kMonocleScale = 1.03;        // pinch out (outside the overview) toggles monocle
constexpr qreal kExitScale = 1.02;           // pinch out while the overview is open leaves it
constexpr qreal kQuickSwitchProgress = 0.84; // a swipe before this point is a quick switch
constexpr qreal kQuickSwitchSwipe = 14.0;    // raw travel that counts as a swipe
constexpr qreal kPointerTravel = 240.0;      // raw travel that crosses the screen at gain 1
constexpr qreal kPointerBaseGain = 1.15;
constexpr qreal kPointerSpeedRef = 7.0;      // raw speed where acceleration starts to bite
constexpr qreal kPointerMaxBoost = 2.4;
constexpr qreal kPointerVelocityDecay = 0.68;
constexpr qreal kSwipeLockDistance = 12.0;
constexpr qreal kDesktopStep = 42.0;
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
// spatial structure that the focus pointer can traverse.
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
            if (m_selectedId.isEmpty()) {
                chooseInitialSelection();
                anchorPointer();
            }
        }
    });
    connect(effects, &EffectsHandler::windowAdded, this, [this](EffectWindow *) {
        if (m_open) {
            rebuildLayout();
        }
    });
    connect(effects, &EffectsHandler::desktopChanged, this, [this](VirtualDesktop *, VirtualDesktop *, EffectWindow *, LogicalOutput *) {
        if (!m_open || m_level >= 2) {
            return;
        }
        rebuildLayout();
        if (!m_rects.contains(m_selectedId)) {
            chooseInitialSelection();
        }
        anchorPointer();
        effects->addRepaintFull();
    });
    connect(effects, &EffectsHandler::screenLockingChanged, this, [this](bool locked) {
        if (locked) {
            m_gesture = false;
            m_swipe = false;
            m_monocleGesture = false;
            m_open = false;
            m_pinchBeganOpen = false;
            m_pinchExit = false;
            m_animation->stop();
            m_progress = 0;
            setState(State::Normal);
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

QString FoloniumOverviewEffect::stateName() const
{
    switch (m_state) {
    case State::Normal:
        return QStringLiteral("normal");
    case State::Overview:
        return QStringLiteral("overview");
    case State::QuickSwitch:
        return QStringLiteral("quick-switch");
    case State::WindowPickup:
        return QStringLiteral("window-pickup");
    case State::WindowDropPreview:
        return QStringLiteral("window-drop-preview");
    }
    return QStringLiteral("normal");
}

void FoloniumOverviewEffect::setState(State state)
{
    if (m_state == state) {
        return;
    }
    const bool wasQuick = m_state == State::QuickSwitch;
    m_state = state;
    Q_EMIT stateChanged();
    if (wasQuick != (state == State::QuickSwitch)) {
        Q_EMIT quickSwitchChanged();
    }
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
    m_pinchBeganOpen = m_state == State::Overview && m_open;
    m_pinchExit = false;
    m_swipeAccum = 0.0;
    m_velocity = QPointF();
    if (m_open) {
        startProgress(1.0);
    }
}

void FoloniumOverviewEffect::pinchGestureUpdate(PointerPinchGestureUpdateEvent *event)
{
    if (!m_gesture || m_monocleGesture) {
        return;
    }

    if (m_state == State::Normal) {
        if (event->scale > kMonocleScale) {
            m_monocleGesture = true;
            return;
        }
        if (event->scale < kOpenScale) {
            startOverview();
        }
        return;
    }

    if (!m_open) {
        return;
    }

    if (m_state == State::Overview && event->scale > kExitScale) {
        m_pinchExit = true;
    }

    if (m_state != State::QuickSwitch && !m_pinchExit) {
        // Continuing to pinch in moves from one desktop to every populated
        // desktop; relaxing a little returns to the single-desktop level.
        if (event->scale < kAllDesktopsScale) {
            setLevel(2);
        } else if (event->scale > kBackToDesktopScale) {
            setLevel(1);
        }
    }

    moveFocusBy(event->delta, true);
}

void FoloniumOverviewEffect::pinchGestureEnd(PointerPinchGestureEndEvent *)
{
    if (!m_gesture) {
        return;
    }
    const bool wasOpen = m_open;
    const bool wasQuick = m_state == State::QuickSwitch;
    const bool exit = m_pinchExit;
    const bool monocle = m_monocleGesture;

    m_gesture = false;
    m_monocleGesture = false;
    m_pinchExit = false;
    m_swipeAccum = 0.0;
    m_velocity = QPointF();
    m_pinchBeganOpen = false;

    if (!wasOpen) {
        if (monocle) {
            toggleMonocleUnderCursor();
        }
        return;
    }

    if (wasQuick || exit) {
        closeOverview(true);
    } else {
        // A completed pinch-in opens the overview and leaves it open. The
        // separate three-finger swipes then move focus inside it.
        persistOverview();
    }
}

void FoloniumOverviewEffect::pinchGestureCancelled(PointerPinchGestureCancelEvent *)
{
    if (!m_gesture) {
        return;
    }
    const bool beganOpen = m_pinchBeganOpen;
    m_gesture = false;
    m_monocleGesture = false;
    m_pinchExit = false;
    m_swipeAccum = 0.0;
    m_velocity = QPointF();
    m_pinchBeganOpen = false;

    if (!beganOpen) {
        if (m_open) {
            closeOverview(false);
        }
    } else {
        persistOverview();
    }
}

void FoloniumOverviewEffect::swipeGestureBegin(PointerSwipeGestureBeginEvent *event)
{
    if (event->fingerCount != kFingers || effects->isScreenLocked()) {
        return;
    }
    if (m_state != State::Overview || !m_open) {
        return;
    }
    m_swipe = true;
    m_swipeAxis = 0;
    m_swipeVector = QPointF();
    m_swipeAccum = 0.0;
    m_velocity = QPointF();
}

void FoloniumOverviewEffect::swipeGestureUpdate(PointerSwipeGestureUpdateEvent *event)
{
    if (!m_swipe || !m_open) {
        return;
    }

    m_swipeVector += event->delta;

    // Lock the swipe to an axis once it is clearly a swipe. At the single
    // desktop level a vertical swipe steps between existing desktops; at the
    // all-desktop level it moves the focus pointer between desktop cells.
    if (m_swipeAxis == 0) {
        if (std::hypot(m_swipeVector.x(), m_swipeVector.y()) < kSwipeLockDistance) {
            return;
        }
        const bool vertical = m_level <= 1 &&
            std::abs(m_swipeVector.y()) > std::abs(m_swipeVector.x()) * 1.5;
        m_swipeAxis = vertical ? 2 : 1;
    }

    if (m_swipeAxis == 2) {
        if (std::abs(m_swipeVector.y()) < kDesktopStep) {
            return;
        }
        switchDesktopBy(m_swipeVector.y() < 0 ? -1 : 1);
        m_swipeVector = QPointF();
        return;
    }

    moveFocusBy(m_swipeVector, false);
    m_swipeVector = QPointF();
}

void FoloniumOverviewEffect::swipeGestureEnd(PointerSwipeGestureEndEvent *)
{
    m_swipe = false;
    m_swipeAxis = 0;
    m_swipeVector = QPointF();
    m_velocity = QPointF();
}

void FoloniumOverviewEffect::swipeGestureCancelled(PointerSwipeGestureCancelEvent *)
{
    m_swipe = false;
    m_swipeAxis = 0;
    m_swipeVector = QPointF();
    m_velocity = QPointF();
}

void FoloniumOverviewEffect::selectWindow(const QString &id)
{
    if (m_state == State::Normal || !m_open) {
        return;
    }
    if (m_rects.contains(id)) {
        setSelected(id);
    }
}

void FoloniumOverviewEffect::activateWindow(const QString &id)
{
    if (m_state == State::Normal) {
        if (EffectWindow *window = effects->findWindow(QUuid(id))) {
            effects->activateWindow(window);
            warpToWindow(window);
        }
        return;
    }
    if (m_rects.contains(id)) {
        setSelected(id);
    }
    closeOverview(true);
}

void FoloniumOverviewEffect::exitOverview(bool commit)
{
    if (m_state != State::Normal) {
        closeOverview(commit);
    }
}

void FoloniumOverviewEffect::startOverview()
{
    if (m_open) {
        return;
    }
    m_quickNeighbours.clear();
    Q_EMIT quickSwitchChanged();

    m_level = 1;
    Q_EMIT levelChanged();
    rebuildLayout();
    if (m_rects.isEmpty()) {
        // An empty current desktop should still lead somewhere useful. If any
        // other existing desktop has windows, open straight into the populated
        // all-desktop view instead of doing nothing.
        m_level = 2;
        Q_EMIT levelChanged();
        rebuildLayout();
    }
    if (m_rects.isEmpty()) {
        m_level = 0;
        Q_EMIT levelChanged();
        return;
    }

    chooseInitialSelection();
    anchorPointer();

    m_commitOnClose = false;
    if (effects->activeFullScreenEffect() && effects->activeFullScreenEffect() != this) {
        effects->setActiveFullScreenEffect(nullptr);
    }
    m_open = true;
    setState(State::Overview);
    setRunning(true);
    if (!isRunning()) {
        m_open = false;
        setState(State::Normal);
        m_level = 0;
        Q_EMIT levelChanged();
        return;
    }
    startProgress(1.0);
    effects->addRepaintFull();
}

void FoloniumOverviewEffect::persistOverview()
{
    if (!m_open || m_state == State::QuickSwitch) {
        return;
    }
    setState(State::Overview);
    if (m_progress < 0.999) {
        startProgress(1.0);
    }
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

void FoloniumOverviewEffect::commitSelection()
{
    if (m_selectedId.isEmpty()) {
        return;
    }
    if (EffectWindow *window = effects->findWindow(QUuid(m_selectedId))) {
        if (window->isMinimized()) {
            window->setMinimized(false);
        }
        effects->activateWindow(window);
        warpToWindow(window);
    }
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
    m_swipeAccum = 0.0;
    Q_EMIT levelChanged();
    Q_EMIT zoomChanged();
    rebuildLayout();
    if (!m_rects.contains(m_selectedId)) {
        chooseInitialSelection();
    }
    anchorPointer();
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
        if (m_commitOnClose) {
            commitSelection();
        }
        m_commitOnClose = false;
        m_quickNeighbours.clear();
        setState(State::Normal);
        setRunning(false);
        m_level = 0;
        Q_EMIT levelChanged();
        m_layout.clear();
        m_desktopCells.clear();
        m_rects.clear();
        m_selectedId.clear();
        m_pointer = QPointF();
        m_velocity = QPointF();
        Q_EMIT layoutChanged();
        Q_EMIT selectedChanged();
    }
}

bool FoloniumOverviewEffect::eligible(EffectWindow *window) const
{
    if (!window || window->isDeleted() || window->isHidden() || window->isMinimized()) {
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

void FoloniumOverviewEffect::chooseInitialSelection()
{
    const QString active = effects->activeWindow() ? effects->activeWindow()->internalId().toString() : QString();
    m_selectedId = m_rects.contains(active) ? active : (m_rects.isEmpty() ? QString() : m_rects.constBegin().key());
    Q_EMIT selectedChanged();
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
        // Empty desktops are not useful in an overview and they steal space
        // from the ones that have windows. Keep the current desktop for
        // orientation even when it is empty.
        QList<VirtualDesktop *> populated;
        for (VirtualDesktop *desktop : desktops) {
            if (desktop == current || !grouped.value(desktop).isEmpty()) {
                populated.append(desktop);
            }
        }

        const int count = populated.size();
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

        for (int i = 0; i < populated.size(); ++i) {
            VirtualDesktop *desktop = populated[i];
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

void FoloniumOverviewEffect::anchorPointer()
{
    const LogicalOutput *activeScreen = effects->activeScreen();
    const QRectF screen = screenRectOf(const_cast<LogicalOutput *>(activeScreen));
    m_velocity = QPointF();
    if (m_rects.contains(m_selectedId)) {
        m_pointer = m_rects.value(m_selectedId).center();
    } else if (!m_rects.isEmpty()) {
        m_pointer = m_rects.constBegin().value().center();
    } else {
        m_pointer = screen.center();
    }
}

void FoloniumOverviewEffect::moveFocusBy(const QPointF &delta, bool allowQuickSwitch)
{
    if (!m_open || delta.isNull()) {
        return;
    }

    m_swipeAccum += std::hypot(delta.x(), delta.y());

    if (allowQuickSwitch && m_state == State::Overview && m_level <= 1 &&
            m_progress < kQuickSwitchProgress && m_swipeAccum > kQuickSwitchSwipe) {
        enterQuickSwitch();
    }

    // A virtual focus pointer rather than four discrete directions: the raw
    // gesture delta moves it continuously, so diagonal movement selects a
    // diagonal neighbour. Velocity is smoothed and used as a speed boost, the
    // way a pointer accelerates when it is moved quickly.
    m_velocity = m_velocity * kPointerVelocityDecay + delta * (1.0 - kPointerVelocityDecay);
    const qreal speed = std::hypot(m_velocity.x(), m_velocity.y());
    const qreal boost = std::min(speed / kPointerSpeedRef, kPointerMaxBoost);

    const LogicalOutput *activeScreen = effects->activeScreen();
    const QRectF screen = screenRectOf(const_cast<LogicalOutput *>(activeScreen));
    if (screen.isValid() && screen.width() > 0) {
        const qreal gain = screen.width() / kPointerTravel * kPointerBaseGain * (1.0 + boost);
        m_pointer += delta * gain;
        m_pointer.setX(std::clamp(m_pointer.x(), screen.left(), screen.right()));
        m_pointer.setY(std::clamp(m_pointer.y(), screen.top(), screen.bottom()));
    }

    selectWindowAtPointer();
}

void FoloniumOverviewEffect::switchDesktopBy(int step)
{
    const QList<VirtualDesktop *> desktops = effects->desktops();
    if (desktops.isEmpty()) {
        return;
    }
    const int index = desktops.indexOf(effects->currentDesktop());
    if (index < 0) {
        return;
    }
    const int next = std::clamp(index + step, 0, int(desktops.size()) - 1);
    if (next == index) {
        return;
    }
    effects->setCurrentDesktop(desktops[next]);
    rebuildLayout();
    if (!m_rects.contains(m_selectedId)) {
        chooseInitialSelection();
    }
    anchorPointer();
    Q_EMIT selectedChanged();
    effects->addRepaintFull();
}

QString FoloniumOverviewEffect::windowAtPointer() const
{
    QString best;
    qreal bestDistance = std::numeric_limits<qreal>::max();
    qreal bestArea = std::numeric_limits<qreal>::max();

    for (auto it = m_rects.cbegin(); it != m_rects.cend(); ++it) {
        const QRectF &rect = it.value();
        const qreal dx = m_pointer.x() < rect.left()
            ? rect.left() - m_pointer.x()
            : (m_pointer.x() > rect.right() ? m_pointer.x() - rect.right() : 0.0);
        const qreal dy = m_pointer.y() < rect.top()
            ? rect.top() - m_pointer.y()
            : (m_pointer.y() > rect.bottom() ? m_pointer.y() - rect.bottom() : 0.0);
        const qreal distance = std::hypot(dx, dy);
        const qreal area = rect.width() * rect.height();
        if (distance < bestDistance - 0.5 || (std::abs(distance - bestDistance) <= 0.5 && area < bestArea)) {
            bestDistance = distance;
            bestArea = area;
            best = it.key();
        }
    }
    return best;
}

void FoloniumOverviewEffect::selectWindowAtPointer()
{
    if (m_rects.isEmpty()) {
        return;
    }
    const QString id = windowAtPointer();
    if (!id.isEmpty()) {
        setSelected(id);
    }
}

QString FoloniumOverviewEffect::neighbourId(int dx, int dy) const
{
    if (m_rects.isEmpty() || (dx == 0 && dy == 0)) {
        return QString();
    }
    QString from = m_selectedId;
    if (!m_rects.contains(from)) {
        const QString active = effects->activeWindow() ? effects->activeWindow()->internalId().toString() : QString();
        from = m_rects.contains(active) ? active : m_rects.constBegin().key();
    }
    const qreal length = std::hypot(qreal(dx), qreal(dy));
    const QPointF direction(dx / length, dy / length);
    const QPointF current = m_rects.value(from).center();

    QString best;
    qreal bestScore = std::numeric_limits<qreal>::max();
    for (auto it = m_rects.cbegin(); it != m_rects.cend(); ++it) {
        if (it.key() == from) {
            continue;
        }
        const QPointF v = it.value().center() - current;
        const qreal distance = std::hypot(v.x(), v.y());
        if (distance < 1.0) {
            continue;
        }
        const qreal cosine = (v.x() * direction.x() + v.y() * direction.y()) / distance;
        // A generous cone still keeps diagonal candidates distinct from the
        // cardinal ones while allowing a diagonal swipe to work.
        if (cosine < 0.18) {
            continue;
        }
        const qreal perpendicular = distance * std::sqrt(std::max(0.0, 1.0 - cosine * cosine));
        const qreal score = perpendicular * 2.0 + distance * 0.35;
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
    if (!quickSwitch()) {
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
    add(QStringLiteral("up-left"), -1, -1);
    add(QStringLiteral("up"), 0, -1);
    add(QStringLiteral("up-right"), 1, -1);
    add(QStringLiteral("left"), -1, 0);
    add(QStringLiteral("right"), 1, 0);
    add(QStringLiteral("down-left"), -1, 1);
    add(QStringLiteral("down"), 0, 1);
    add(QStringLiteral("down-right"), 1, 1);
}

void FoloniumOverviewEffect::enterQuickSwitch()
{
    if (quickSwitch()) {
        return;
    }
    setState(State::QuickSwitch);

    // The quick card is one window, but intent is spatial: use the populated
    // all-desktop layout to decide what the focus pointer can reach. The QML
    // quick view hides the desktop cells.
    setLevel(2);

    const QString active = effects->activeWindow() ? effects->activeWindow()->internalId().toString() : QString();
    m_selectedId = m_rects.contains(active) ? active : (m_rects.isEmpty() ? QString() : m_rects.constBegin().key());
    anchorPointer();
    refreshQuickNeighbours();
    Q_EMIT selectedChanged();
    effects->addRepaintFull();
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
