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
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>
#include <QVariantAnimation>
#include <QVector>

#include <KConfigGroup>
#include <KSharedConfig>
#include <PlasmaActivities/Info>

#include <algorithm>
#include <cmath>
#include <limits>

namespace KWin
{

namespace
{
constexpr int kFingers = 3;
constexpr qreal kProgressStart = 0.995;      // any real pinch starts shrinking the windows
constexpr qreal kProgressFull = 0.86;        // this pinch scale gives a fully open level 1
constexpr qreal kAllDesktopsScale = 0.80;    // below this pinch scale, show every populated desktop
constexpr qreal kBackToDesktopScale = 0.92;  // relaxing this far returns from level 2 to level 1
constexpr qreal kActivitiesScale = 0.72;     // below this pinch scale, show activities
constexpr qreal kBackToDesktopsScale = 0.79; // relaxing this far returns from activities to desktops
constexpr qreal kTabsScale = 1.02;           // pinch out from state 1 to show tabs
constexpr qreal kTabsExitScale = 0.94;       // pinch this far back in to leave the tab view
constexpr qreal kCommitProgress = 0.12;      // release below this is a cancel
constexpr qreal kSnapProgress = 0.15;        // once past this, settle fully into state 1
constexpr qreal kZoomInDelta = 0.008;        // relax this much from the minimum to zoom in
constexpr qreal kMonocleScale = 1.03;        // pinch out (outside the overview) toggles monocle
constexpr qreal kPointerTravel = 560.0;      // raw travel that crosses the screen at gain 1
constexpr qreal kPointerBaseGain = 1.0;
constexpr qreal kPointerSpeedRef = 9.0;      // raw speed where acceleration starts to bite
constexpr qreal kPointerMaxBoost = 1.6;
constexpr qreal kPointerVelocityDecay = 0.68;
constexpr qreal kSmallWindowHold = 1.15;    // resistance when leaving a small window
constexpr qreal kSmallWindowAcquire = 0.5;  // help entering a small window
constexpr qreal kState2SmallBias = 1.3;     // extra gravity for small windows in state 2
constexpr int kAnimationMs = 240;
constexpr auto kConfigGroup = "Effect-foloniumgestureoverview";

QRectF screenRectOf(LogicalOutput *screen)
{
    return screen ? QRectF(screen->geometry()) : QRectF();
}

qreal progressForScale(qreal scale)
{
    if (scale >= kProgressStart) {
        return 0.0;
    }
    return std::clamp((kProgressStart - scale) / (kProgressStart - kProgressFull), 0.0, 1.0);
}

bool nearlySameRect(const QRectF &a, const QRectF &b)
{
    return std::abs(a.x() - b.x()) < 4 && std::abs(a.y() - b.y()) < 4 &&
        std::abs(a.width() - b.width()) < 4 && std::abs(a.height() - b.height()) < 4;
}


// kitty's quick-access terminal is a wlr-layer-shell overlay, so KWin renders
// it above the overview. Hide it when the overview opens; it is not part of
// the window overview and must not sit on top of it.
QString kittyPanelSocket()
{
    const QDir dir(QStringLiteral("/tmp"));
    const QStringList names = dir.entryList({QStringLiteral("kitty-quick-access.sock*")},
                                            QDir::Files | QDir::System, QDir::Time);
    for (const QString &name : names) {
        const QString path = dir.filePath(name);
        if (QFileInfo::exists(path)) {
            return path;
        }
    }
    return QString();
}

void hideKittyPanel()
{
    const QString socket = kittyPanelSocket();
    if (socket.isEmpty()) {
        return;
    }
    QProcess::startDetached(QStringLiteral("kitten"), {
        QStringLiteral("@"),
        QStringLiteral("--to"),
        QStringLiteral("unix:") + socket,
        QStringLiteral("resize-os-window"),
        QStringLiteral("--action=hide"),
    });
}

QString tabProviderPath()
{
    QString path = QStandardPaths::findExecutable(QStringLiteral("folonium-tabs"));
    if (path.isEmpty()) {
        path = QDir::homePath() + QStringLiteral("/.local/bin/folonium-tabs");
    }
    return path;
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

// Monocle windows all share one geometry, so the overview's synthetic slot
// order must not depend on the current focus or the stacking order. A stable
// id sort keeps every window in the same overview slot while focus moves.
void stableWindowOrder(QList<EffectWindow *> &windows)
{
    std::sort(windows.begin(), windows.end(), [](EffectWindow *a, EffectWindow *b) {
        return a->internalId().toString() < b->internalId().toString();
    });
}
}

FoloniumOverviewEffect::FoloniumOverviewEffect()
{
    setViewCachingEnabled(true);
    setSource(QUrl(QStringLiteral("qrc:/folonium/overview/qml/Overview.qml")));
    input()->installInputEventSpy(this);

    // The tab provider (state 0) needs the AT-SPI accessibility bus. Ask for
    // it at startup instead of depending on a screen-reader session.
    QDBusMessage accessibility = QDBusMessage::createMethodCall(
        QStringLiteral("org.a11y.Bus"), QStringLiteral("/org/a11y/bus"),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Set"));
    accessibility << QStringLiteral("org.a11y.Status") << QStringLiteral("IsEnabled")
                  << QVariant::fromValue(QDBusVariant(true));
    QDBusConnection::sessionBus().asyncCall(accessibility);

    loadSettings();
    // Always keep the scratchpad ids fresh: even when scratchpad windows are
    // hidden from the overview, a shown scratchpad window is not minimized
    // and has to be excluded by id.
    requestScratchpadState();

    m_tabActivateTimer = new QTimer(this);
    m_tabActivateTimer->setSingleShot(true);
    m_tabActivateTimer->setInterval(40);
    connect(m_tabActivateTimer, &QTimer::timeout, this, [this]() {
        if (m_tabMode && m_selectedTab >= 0) {
            requestActivateTab(m_selectedTab);
        }
    });

    m_tabPrefetchTimer = new QTimer(this);
    m_tabPrefetchTimer->setSingleShot(true);
    m_tabPrefetchTimer->setInterval(120);
    connect(m_tabPrefetchTimer, &QTimer::timeout, this, [this]() {
        if (!m_open || m_tabMode || m_selectedId.isEmpty() ||
                m_gestureMode == QStringLiteral("single")) {
            return;
        }
        if (EffectWindow *window = effects->findWindow(QUuid(m_selectedId))) {
            requestTabs(window);
        }
    });

    m_animation = new QVariantAnimation(this);
    m_animation->setDuration(kAnimationMs);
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
    connect(effects, &EffectsHandler::screenLockingChanged, this, [this](bool locked) {
        if (locked) {
            m_gesture = false;
            m_monocleGesture = false;
            m_open = false;
            m_animation->stop();
            m_progress = 0;
            setState(State::Normal);
            Q_EMIT progressChanged();
            Q_EMIT zoomChanged();
            setSceneActive(false);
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
    loadSettings();
    requestScratchpadState();
    if (m_gestureMode == QStringLiteral("single")) {
        if (m_tabMode) {
            exitTabMode();
        }
        if (m_open && m_level != 2) {
            setLevel(2);
        }
    }
    if (m_open) {
        rebuildLayout();
        effects->addRepaintFull();
    }
}

void FoloniumOverviewEffect::loadSettings()
{
    // The settings page and helper write kwinrc from another process. Reparse
    // so a reconfigure triggered after such a write never reads stale cache.
    KSharedConfig::openConfig()->reparseConfiguration();
    const KConfigGroup group(KSharedConfig::openConfig(), QString::fromLatin1(kConfigGroup));
    m_showDesktopNumbers = group.readEntry(QStringLiteral("ShowDesktopNumbers"), true);
    m_showWindowTitles = group.readEntry(QStringLiteral("ShowWindowTitles"), true);
    // Minimized and scratchpad-parked windows are hidden from the gesture by
    // default; both switches put them back in the overview.
    m_showMinimizedWindows = group.readEntry(QStringLiteral("ShowMinimizedWindows"), false);
    m_showScratchpadWindows = group.readEntry(QStringLiteral("ShowScratchpadWindows"), false);
    m_sharedCenter = group.readEntry(QStringLiteral("SharedCenter"), true);
    m_warpPointer = group.readEntry(QStringLiteral("WarpPointer"), true);
    m_padding = std::clamp(group.readEntry(QStringLiteral("Padding"), 8), 0, 96);
    m_windowGap = std::clamp(group.readEntry(QStringLiteral("WindowGap"), 2), 0, 32);
    const QString layout = group.readEntry(QStringLiteral("Layout"), QStringLiteral("clock"));
    m_layoutStyle = layout == QStringLiteral("grid") ? QStringLiteral("grid") : QStringLiteral("clock");
    const QString gesture = group.readEntry(QStringLiteral("GestureMode"), QStringLiteral("full"));
    m_gestureMode = gesture == QStringLiteral("single") ? QStringLiteral("single") : QStringLiteral("full");
    Q_EMIT settingsChanged();
}

void FoloniumOverviewEffect::requestScratchpadState()
{
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("xyz.vaughanm.folonium"),
        QStringLiteral("/saver"),
        QStringLiteral("xyz.vaughanm.folonium"),
        QStringLiteral("GetScratchpad"));
    QDBusPendingCall call = QDBusConnection::sessionBus().asyncCall(message);
    auto *watcher = new QDBusPendingCallWatcher(call, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, watcher](QDBusPendingCallWatcher *) {
                const QDBusMessage reply = watcher->reply();
                watcher->deleteLater();
                if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
                    return;
                }
                applyScratchpadState(reply.arguments().constFirst().toString());
            });
}

void FoloniumOverviewEffect::applyScratchpadState(const QString &raw)
{
    QSet<QString> ids;
    const QJsonDocument document = QJsonDocument::fromJson(raw.toUtf8());
    if (document.isObject()) {
        const QJsonObject object = document.object();
        const QJsonArray order = object.value(QStringLiteral("order")).toArray();
        for (const QJsonValue &value : order) {
            ids.insert(value.toString());
        }
        // Clones are normally in order too; include them defensively.
        const QJsonArray clones = object.value(QStringLiteral("clones")).toArray();
        for (const QJsonValue &value : clones) {
            ids.insert(value.toString());
        }
    }
    if (ids == m_scratchpadIds) {
        return;
    }
    m_scratchpadIds = ids;
    if (m_open) {
        rebuildLayout();
        if (!m_rects.contains(m_selectedId)) {
            chooseInitialSelection();
        }
        anchorPointer();
        effects->addRepaintFull();
    }
}

int FoloniumOverviewEffect::requestedEffectChainPosition() const
{
    return 95;
}

void FoloniumOverviewEffect::setSceneActive(bool active)
{
    if (m_sceneActive == active) {
        return;
    }
    m_sceneActive = active;
    Q_EMIT sceneActiveChanged();
}

void FoloniumOverviewEffect::setState(State state)
{
    m_state = state;
}

qreal FoloniumOverviewEffect::zoom() const
{
    // Level 1 is only slightly zoomed out; level 2 fills its cells; level 3
    // pulls the activity grid further away from the viewer.
    const qreal target = m_level >= 3 ? 0.86 : (m_level >= 2 ? 1.0 : 0.85);
    return 1.0 + (target - 1.0) * std::clamp(m_progress, 0.0, 1.0);
}

void FoloniumOverviewEffect::pinchGestureBegin(PointerPinchGestureBeginEvent *event)
{
    if (event->fingerCount != kFingers || effects->isScreenLocked()) {
        return;
    }
    requestScratchpadState();
    m_gesture = true;
    m_monocleGesture = false;
    m_gestureBlocked = false;
    m_progressSettled = false;
    m_selectionMoved = false;
    m_levelFloor = 0;
    m_minScale = 1.0;
    m_velocity = QPointF();
}

void FoloniumOverviewEffect::pinchGestureUpdate(PointerPinchGestureUpdateEvent *event)
{
    if (!m_gesture || m_monocleGesture || m_gestureBlocked) {
        return;
    }

    if (m_state == State::Normal) {
        if (event->scale > kMonocleScale) {
            m_monocleGesture = true;
            return;
        }
        const qreal progress = progressForScale(event->scale);
        if (progress <= 0.0) {
            return;
        }
        if (!m_open) {
            startOverview(progress);
        }
        if (!m_open) {
            return;
        }
    }

    if (!m_open) {
        return;
    }

    m_minScale = std::min(m_minScale, event->scale);

    if (m_gestureMode != QStringLiteral("single")) {
        // Tab view works from either the single-desktop or all-desktop level,
        // so a single-window desktop can still jump from level 2 to its tabs.
        const qreal tabsEnterScale = m_selectionMoved ? 1.05 : kTabsScale;
        if (!m_tabMode && m_level <= 2 && event->scale > tabsEnterScale) {
            enterTabMode();
        } else if (m_tabMode && event->scale < kTabsExitScale) {
            exitTabMode();
        }

        if (!m_tabMode) {
            if (event->scale < kActivitiesScale) {
                setLevel(3);
            } else if (m_level >= 3 && event->scale > kBackToDesktopsScale &&
                       (m_level > m_levelFloor || m_minScale < kActivitiesScale)) {
                setLevel(2);
            } else if (event->scale < (m_selectionMoved ? 0.76 : kAllDesktopsScale)) {
                setLevel(2);
            } else if (m_level == 2 && event->scale > kBackToDesktopScale &&
                       event->scale > m_minScale + kZoomInDelta &&
                       (m_level > m_levelFloor || m_minScale < kAllDesktopsScale)) {
                // Relaxing the pinch zooms back into the desktop the focus
                // pointer is on, keeping the selected window.
                setLevel(1);
                if (!m_progressSettled || m_progress < 0.999) {
                    m_progressSettled = true;
                    startProgress(1.0);
                }
            }
        }
    }

    if (!m_progressSettled) {
        const qreal progress = progressForScale(event->scale);
        setProgress(progress);
        if (progress >= kSnapProgress) {
            // A small pinch is enough; settle the rest of the zoom-out so the
            // user does not have to hold an exact pinch distance.
            m_progressSettled = true;
            startProgress(1.0);
        }
    }

    moveFocusBy(event->delta);
}

void FoloniumOverviewEffect::pinchGestureEnd(PointerPinchGestureEndEvent *)
{
    if (!m_gesture) {
        return;
    }
    const bool wasOpen = m_open;
    const bool monocle = m_monocleGesture;
    const bool commit = m_progress >= kCommitProgress;
    m_gesture = false;
    m_monocleGesture = false;
    m_velocity = QPointF();

    if (wasOpen) {
        if (commit) {
            // Play the exit animation on the selected window's desktop, not
            // the desktop the gesture started from.
            switchToSelectedDesktop();
            captureRealLayout();
        }
        closeOverview(commit);
    } else if (monocle) {
        toggleMonocleUnderCursor();
    }
    m_progressSettled = false;
}

void FoloniumOverviewEffect::pinchGestureCancelled(PointerPinchGestureCancelEvent *)
{
    if (!m_gesture) {
        return;
    }
    m_gesture = false;
    m_monocleGesture = false;
    m_progressSettled = false;
    m_velocity = QPointF();
    if (m_tabMode) {
        exitTabMode();
    }
    if (m_open) {
        closeOverview(false);
    }
}

void FoloniumOverviewEffect::startOverview(qreal initialProgress)
{
    if (m_open) {
        return;
    }

    m_animation->stop();
    // Apply the new opening state without opacity/position transitions. The
    // cached QML scene sits at the closed (black) state; letting its Behaviors
    // animate from there makes the first frame flash before the real desktops
    // appear. With animations disabled the scene snaps to the opening frame
    // before it is shown.
    setSceneActive(false);

    // Choose the opening level from what actually exists:
    //   windows in another activity          -> level 3
    //   windows on another desktop           -> level 2
    //   one window on this desktop           -> level 2
    //   a monocle stack on this desktop      -> level 2 (no separate level 1)
    //   otherwise                            -> level 1
    // The gesture is blocked only when there is no eligible window anywhere.
    const QList<VirtualDesktop *> desktops = effects->desktops();
    VirtualDesktop *current = effects->currentDesktop();
    int totalWindows = 0;
    int currentActivityWindows = 0;
    bool otherActivity = false;
    bool otherDesktop = false;
    QList<EffectWindow *> currentDesktopWindows;
    for (EffectWindow *window : effects->stackingOrder()) {
        if (!eligible(window, true)) {
            continue;
        }
        ++totalWindows;
        if (!window->isOnCurrentActivity()) {
            otherActivity = true;
            continue;
        }
        ++currentActivityWindows;
        VirtualDesktop *desktop = desktopFor(window, desktops);
        if (!desktop || desktop == current) {
            if (desktop) {
                currentDesktopWindows.append(window);
            }
            continue;
        }
        otherDesktop = true;
    }

    // A monocle desktop already looks desktop-like at level 2, so opening it
    // should skip the window-ring level 1 entirely.
    const QRectF activeScreenRect = screenRectOf(const_cast<LogicalOutput *>(effects->activeScreen()));
    const QList<EffectWindow *> currentMonocle = monocleGroupFor(currentDesktopWindows, activeScreenRect);
    const bool currentIsMonocle = activeScreenRect.isValid() &&
        currentMonocle.size() >= 2 &&
        currentMonocle.size() == currentDesktopWindows.size();

    if (totalWindows == 0) {
        m_gestureBlocked = true;
        m_level = 0;
        Q_EMIT levelChanged();
        m_layout.clear();
        m_fromLayout.clear();
        m_desktopCells.clear();
        m_sharedCellRect = QRectF();
        m_rects.clear();
        Q_EMIT layoutChanged();
        return;
    }

    int targetLevel = 1;
    if (m_gestureMode == QStringLiteral("single")) {
        // One fixed level: desktops with monocle stacks split into separate
        // cells. No desktop, activity or tab level changes.
        targetLevel = 2;
    } else if (otherActivity) {
        targetLevel = 3;
    } else if (otherDesktop || currentActivityWindows <= 1 || currentIsMonocle) {
        targetLevel = 2;
    }

    m_level = targetLevel;
    m_levelFloor = targetLevel;
    Q_EMIT levelChanged();
    rebuildLayout();
    if (m_rects.isEmpty()) {
        m_gestureBlocked = true;
        m_level = 0;
        Q_EMIT levelChanged();
        m_layout.clear();
        m_fromLayout.clear();
        m_desktopCells.clear();
        m_activityCells.clear();
        m_activityList.clear();
        m_activityDesktopList.clear();
        m_sharedCellRect = QRectF();
        m_rects.clear();
        Q_EMIT layoutChanged();
        return;
    }

    chooseInitialSelection();
    anchorPointer();
    captureRealLayout();

    m_commitOnClose = false;
    if (effects->activeFullScreenEffect() && effects->activeFullScreenEffect() != this) {
        effects->setActiveFullScreenEffect(nullptr);
    }
    hideKittyPanel();
    m_progress = std::clamp(initialProgress, 0.0, 1.0);
    Q_EMIT progressChanged();
    Q_EMIT zoomChanged();
    setSceneActive(true);
    m_open = true;
    setState(State::Overview);
    setRunning(true);
    if (m_gestureMode != QStringLiteral("single")) {
        if (EffectWindow *window = effects->findWindow(QUuid(m_selectedId))) {
            requestTabs(window);
        }
    }
    if (!isRunning()) {
        m_open = false;
        setState(State::Normal);
        setSceneActive(false);
        m_level = 0;
        Q_EMIT levelChanged();
        return;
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
    if (m_tabMode) {
        EffectWindow *window = effects->findWindow(QUuid(m_tabWindowId));
        if (!window) {
            window = effects->findWindow(QUuid(m_selectedId));
        }
        if (window) {
            if (window->isMinimized()) {
                window->setMinimized(false);
            }
            effects->activateWindow(window);
            warpToWindow(window);
            requestActivateTab(m_selectedTab);
        }
        return;
    }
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

    QEasingCurve curve(QEasingCurve::BezierSpline);
    if (target >= m_progress) {
        // Enter overview: cubic-bezier(0.16, 1, 0.3, 1)
        curve.addCubicBezierSegment(QPointF(0.16, 1.0), QPointF(0.3, 1.0), QPointF(1.0, 1.0));
    } else {
        // Exit overview: cubic-bezier(0.65, 0, 0.35, 1)
        curve.addCubicBezierSegment(QPointF(0.65, 0.0), QPointF(0.35, 1.0), QPointF(1.0, 1.0));
    }
    m_animation->setEasingCurve(curve);
    m_animation->start();
}

void FoloniumOverviewEffect::setProgress(qreal progress)
{
    progress = std::clamp(progress, 0.0, 1.0);
    if (qFuzzyCompare(m_progress + 1.0, progress + 1.0)) {
        return;
    }
    m_progress = progress;
    Q_EMIT progressChanged();
    Q_EMIT zoomChanged();
    effects->addRepaintFull();
}

void FoloniumOverviewEffect::captureRealLayout()
{
    // Where the current desktop's windows really are. The QML scene
    // interpolates from these rects, so the real windows shrink into the
    // overview instead of fading in from a black frame.
    m_fromLayout.clear();
    const QList<VirtualDesktop *> desktops = effects->desktops();
    VirtualDesktop *current = effects->currentDesktop();
    for (EffectWindow *window : effects->stackingOrder()) {
        if (!eligible(window) || desktopFor(window, desktops) != current) {
            continue;
        }
        const QRectF rect = window->frameGeometry();
        m_fromLayout.insert(window->internalId().toString(),
                            QVariantList{rect.x(), rect.y(), rect.width(), rect.height()});
    }
    Q_EMIT layoutChanged();
}

void FoloniumOverviewEffect::switchToSelectedDesktop()
{
    if (m_selectedId.isEmpty()) {
        return;
    }
    EffectWindow *window = effects->findWindow(QUuid(m_selectedId));
    if (!window) {
        return;
    }
    VirtualDesktop *desktop = nullptr;
    if (!window->isOnAllDesktops() && !window->desktops().isEmpty()) {
        desktop = window->desktops().first();
    }
    if (!desktop || desktop == effects->currentDesktop()) {
        return;
    }
    if (effects->desktops().contains(desktop)) {
        effects->setCurrentDesktop(desktop);
    }
}

int FoloniumOverviewEffect::desktopWindowCount(VirtualDesktop *desktop) const
{
    if (!desktop) {
        return 0;
    }
    const QList<VirtualDesktop *> desktops = effects->desktops();
    int count = 0;
    for (EffectWindow *window : effects->stackingOrder()) {
        if (eligible(window) && desktopFor(window, desktops) == desktop) {
            ++count;
        }
    }
    return count;
}

int FoloniumOverviewEffect::populatedActivityCount() const
{
    QSet<QString> activities;
    for (EffectWindow *window : effects->stackingOrder()) {
        if (!eligible(window, true)) {
            continue;
        }
        const QString activity = window->activities().isEmpty()
            ? effects->currentActivity()
            : window->activities().first();
        activities.insert(activity);
    }
    if (activities.isEmpty() && !effects->currentActivity().isEmpty()) {
        activities.insert(effects->currentActivity());
    }
    return activities.size();
}

void FoloniumOverviewEffect::setLevel(int level)
{
    if (m_level == level) {
        return;
    }
    if (level >= 2 && m_tabMode) {
        exitTabMode();
    }
    if (level == 3 && m_level < 3 && populatedActivityCount() <= 1) {
        return;
    }
    if (level == 1 && m_level >= 2) {
        // A desktop with one window has no useful level-1 overview. Stay in
        // the all-desktop view; release still focuses the window on it.
        VirtualDesktop *target = effects->currentDesktop();
        if (EffectWindow *window = effects->findWindow(QUuid(m_selectedId))) {
            if (!window->isOnAllDesktops() && !window->desktops().isEmpty()) {
                target = window->desktops().first();
            }
        }
        if (desktopWindowCount(target) <= 1) {
            return;
        }
        // Zoom into the desktop of the selected window, not the desktop the
        // gesture started from.
        switchToSelectedDesktop();
        captureRealLayout();
    }
    m_level = level;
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
        m_progressSettled = false;
        m_tabMode = false;
        m_tabs.clear();
        m_tabRects.clear();
        m_selectedTab = 0;
        m_tabWindowId.clear();
        m_tabAppIcon.clear();
        if (m_tabActivateTimer) {
            m_tabActivateTimer->stop();
        }
        if (m_tabPrefetchTimer) {
            m_tabPrefetchTimer->stop();
        }
        if (m_tabProcess) {
            m_tabProcess->kill();
            m_tabProcess->deleteLater();
            m_tabProcess = nullptr;
        }
        m_tabRequestWindowId.clear();
        Q_EMIT tabsChanged();
        setState(State::Normal);
        setSceneActive(false);
        setRunning(false);
        m_level = 0;
        Q_EMIT levelChanged();
        m_layout.clear();
        m_fromLayout.clear();
        m_desktopCells.clear();
        m_sharedCellRect = QRectF();
        m_rects.clear();
        m_selectedId.clear();
        m_pointer = QPointF();
        m_velocity = QPointF();
        Q_EMIT layoutChanged();
        Q_EMIT selectedChanged();
    }
}

bool FoloniumOverviewEffect::eligible(EffectWindow *window, bool anyActivity) const
{
    if (!window || window->isDeleted()) {
        return false;
    }
    // Minimized windows and parked scratchpad windows are excluded by default
    // so the gesture only offers live workspace windows. The settings toggles
    // put them back (for example to restore a minimized window from the
    // overview or to borrow a scratchpad window).
    const bool minimized = window->isMinimized();
    if (minimized && !m_showMinimizedWindows) {
        return false;
    }
    if (!m_showScratchpadWindows && m_scratchpadIds.contains(window->internalId().toString())) {
        return false;
    }
    // isHidden() is true for minimized windows, so only apply that filter to
    // windows that are actually visible.
    const bool fullscreen = window->isFullScreen();
    if (!minimized && !fullscreen && window->isHidden()) {
        return false;
    }
    if (!anyActivity && !window->isOnCurrentActivity()) {
        return false;
    }
    if (window->isNotification() || window->isOnScreenDisplay() || window->isSpecialWindow()) {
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

QList<EffectWindow *> FoloniumOverviewEffect::monocleGroupFor(const QList<EffectWindow *> &windows,
                                                               const QRectF &screen) const
{
    // A monocle desktop is a stack of windows sharing one full-screen
    // geometry. Floating windows can live on the same desktop without being
    // part of that stack, so return only the largest matching full-screen
    // group; everything else keeps its real rectangle.
    QList<EffectWindow *> monocleGroup;
    for (EffectWindow *candidate : windows) {
        const QRectF candidateRect = rectFor(candidate);
        if (candidateRect.width() < screen.width() * 0.7 ||
                candidateRect.height() < screen.height() * 0.7) {
            continue;
        }
        QList<EffectWindow *> group;
        for (EffectWindow *other : windows) {
            if (nearlySameRect(candidateRect, rectFor(other))) {
                group.append(other);
            }
        }
        if (group.size() > monocleGroup.size()) {
            monocleGroup = group;
        }
    }
    return monocleGroup;
}

QHash<EffectWindow *, QRectF> FoloniumOverviewEffect::sourceRectsFor(const QList<EffectWindow *> &windows,
                                                                     const QRectF &screen,
                                                                     const QRectF &monocleArea) const
{
    QHash<EffectWindow *, QRectF> result;
    if (windows.isEmpty()) {
        return result;
    }

    // A fullscreen window covers its whole desktop cell at real geometry,
    // hiding every other window on that desktop behind it. Expand the whole
    // desktop into synthetic slots (like a monocle stack) so all of its
    // windows stay visible in the overview. The tiling script does not react
    // to fullscreen at all; this is overview-only presentation.
    const bool anyFullscreen = std::any_of(windows.begin(), windows.end(),
                                           [](EffectWindow *window) { return window->isFullScreen(); });
    if (anyFullscreen && windows.size() >= 2) {
        QList<EffectWindow *> ordered = windows;
        stableWindowOrder(ordered);
        const QVector<QRectF> slotRects = monocleRects(ordered.size(), monocleArea, 12.0);
        for (int i = 0; i < ordered.size() && i < slotRects.size(); ++i) {
            result.insert(ordered[i], slotRects[i]);
        }
        return result;
    }

    QList<EffectWindow *> monocleGroup = monocleGroupFor(windows, screen);

    if (monocleGroup.size() >= 2) {
        stableWindowOrder(monocleGroup);
        const QVector<QRectF> slotRects = monocleRects(monocleGroup.size(), monocleArea, 12.0);
        for (int i = 0; i < monocleGroup.size() && i < slotRects.size(); ++i) {
            result.insert(monocleGroup[i], slotRects[i]);
        }
    }

    for (EffectWindow *window : windows) {
        if (!result.contains(window)) {
            result.insert(window, rectFor(window));
        }
    }
    return result;
}

// The centre cell holds the windows that are on every desktop (at the
// activity level: on every activity too). They belong to no single cell, so
// at level 2 and up they sit in the middle of the ring/grid instead of being
// duplicated into each desktop cell or hidden in the current desktop's cell.
QRectF FoloniumOverviewEffect::sharedCellRect(const QRectF &screen, int count) const
{
    if (count <= 0 || !screen.isValid()) {
        return QRectF();
    }
    const qreal w = screen.width() * 0.36;
    const qreal h = screen.height() * 0.36;
    return QRectF(screen.center().x() - w / 2.0, screen.center().y() - h / 2.0, w, h);
}

// Shrink any desktop/activity cell that would run under the centre cell,
// keeping each cell's centre fixed, so the shared windows get clear space
// without displacing the ring.
void FoloniumOverviewEffect::shrinkCellsAroundShared(QVector<QRectF> &cells, const QRectF &shared) const
{
    if (!shared.isValid()) {
        return;
    }
    const qreal pad = std::max<qreal>(m_padding, 4) + 4.0;
    const QRectF keepOut = shared.adjusted(-pad, -pad, pad, pad);
    for (QRectF &cell : cells) {
        const QRectF original = cell;
        qreal scale = 1.0;
        while (scale > 0.35) {
            const qreal w = original.width() * scale;
            const qreal h = original.height() * scale;
            cell = QRectF(original.center().x() - w / 2.0,
                          original.center().y() - h / 2.0, w, h);
            if (!cell.intersects(keepOut)) {
                break;
            }
            scale -= 0.05;
        }
    }
}

QVector<QRectF> FoloniumOverviewEffect::layoutRects(int count, const QRectF &area, qreal gap) const
{
    QVector<QRectF> rects;
    if (count <= 0 || !area.isValid()) {
        return rects;
    }

    if (m_layoutStyle != QStringLiteral("grid")) {
        // Clock/radial layout: items sit around the screen centre, starting at
        // the top and moving clockwise. For every count, find the largest cell
        // that still fits the ring without overlapping. That lets two items
        // use nearly half the screen each instead of sitting in a small ring.
        constexpr qreal kPi = 3.14159265358979323846;
        const QPointF center = area.center();
        if (count == 1) {
            const qreal w = area.width() * 0.52;
            const qreal h = area.height() * 0.52;
            rects.append(QRectF(center.x() - w / 2, center.y() - h / 2, w, h));
            return rects;
        }

        const qreal margin = std::max(0.0, gap);

        if (count == 4) {
            // Four items in a 2x2 quadrant grid: much more compact than the
            // cardinal-point ring, which leaves the corners empty. Largest
            // screen-aspect cells that fit side by side, row-major order.
            const qreal between = std::max(margin, 8.0);
            qreal cellW = std::max(1.0, (area.width() - 2.0 * margin - between) / 2.0);
            qreal cellH = cellW * area.height() / area.width();
            const qreal maxCellH = std::max(1.0, (area.height() - 2.0 * margin - between) / 2.0);
            if (cellH > maxCellH) {
                cellH = maxCellH;
                cellW = cellH * area.width() / area.height();
            }
            const qreal totalW = 2.0 * cellW + between;
            const qreal totalH = 2.0 * cellH + between;
            const qreal startX = area.x() + (area.width() - totalW) / 2.0;
            const qreal startY = area.y() + (area.height() - totalH) / 2.0;
            for (int i = 0; i < 4; ++i) {
                const int column = i % 2;
                const int row = i / 2;
                rects.append(QRectF(startX + column * (cellW + between),
                                    startY + row * (cellH + between),
                                    cellW, cellH));
            }
            return rects;
        }

        qreal cosMax = 0.0;
        qreal sinMax = 0.0;
        for (int i = 0; i < count; ++i) {
            const qreal angle = -kPi / 2.0 + 2.0 * kPi * i / count;
            cosMax = std::max(cosMax, std::abs(std::cos(angle)));
            sinMax = std::max(sinMax, std::abs(std::sin(angle)));
        }

        // Try growing the cell until the ring either leaves the screen or two
        // cells get closer than the configured padding.
        auto fits = [&](qreal fraction) {
            const qreal cellW = area.width() * fraction;
            const qreal cellH = area.height() * fraction;
            const qreal usableW = area.width() - cellW - 2.0 * margin;
            const qreal usableH = area.height() - cellH - 2.0 * margin;
            if (usableW <= 0.0 || usableH <= 0.0) {
                return false;
            }
            const qreal radiusX = cosMax > 0.001 ? usableW / (2.0 * cosMax) : usableW / 2.0;
            const qreal radiusY = sinMax > 0.001 ? usableH / (2.0 * sinMax) : usableH / 2.0;
            QVector<QRectF> trial;
            trial.reserve(count);
            for (int i = 0; i < count; ++i) {
                const qreal angle = -kPi / 2.0 + 2.0 * kPi * i / count;
                trial.append(QRectF(center.x() + radiusX * std::cos(angle) - cellW / 2.0,
                                    center.y() + radiusY * std::sin(angle) - cellH / 2.0,
                                    cellW, cellH));
            }
            for (int a = 0; a < trial.size(); ++a) {
                const QRectF inflated = trial[a].adjusted(-margin / 2.0, -margin / 2.0,
                                                          margin / 2.0, margin / 2.0);
                for (int b = a + 1; b < trial.size(); ++b) {
                    if (inflated.intersects(trial[b])) {
                        return false;
                    }
                }
            }
            return true;
        };

        qreal fraction = 0.04;
        for (qreal candidate = 0.49; candidate >= 0.04; candidate -= 0.005) {
            if (fits(candidate)) {
                fraction = candidate;
                break;
            }
        }

        const qreal cellW = area.width() * fraction;
        const qreal cellH = area.height() * fraction;
        const qreal usableW = area.width() - cellW - 2.0 * margin;
        const qreal usableH = area.height() - cellH - 2.0 * margin;
        const qreal radiusX = cosMax > 0.001 ? usableW / (2.0 * cosMax) : usableW / 2.0;
        const qreal radiusY = sinMax > 0.001 ? usableH / (2.0 * sinMax) : usableH / 2.0;
        for (int i = 0; i < count; ++i) {
            const qreal angle = -kPi / 2.0 + 2.0 * kPi * i / count;
            const qreal x = center.x() + radiusX * std::cos(angle) - cellW / 2.0;
            const qreal y = center.y() + radiusY * std::sin(angle) - cellH / 2.0;
            rects.append(QRectF(x, y, cellW, cellH));
        }
        return rects;
    }

    const int columns = count <= 2 ? std::max(1, count) : (count <= 4 ? 2 : 3);
    const int rows = (count + columns - 1) / columns;
    const qreal padding = std::max(0.0, gap);
    const qreal availableW = std::max(1.0, area.width() - 2.0 * padding);
    const qreal availableH = std::max(1.0, area.height() - 2.0 * padding);
    qreal cellW = std::min(availableW / std::max(1, columns),
                           availableH / std::max(1, rows) * area.width() / area.height());
    const qreal cellH = cellW * area.height() / area.width();
    const qreal totalW = columns * cellW + (columns - 1) * padding;
    const qreal totalH = rows * cellH + (rows - 1) * padding;
    const qreal startX = area.x() + (area.width() - totalW) / 2;
    const qreal startY = area.y() + (area.height() - totalH) / 2;
    for (int i = 0; i < count; ++i) {
        const int column = i % columns;
        const int row = i / columns;
        rects.append(QRectF(startX + column * (cellW + padding),
                            startY + row * (cellH + padding), cellW, cellH));
    }
    return rects;
}

QVector<QRectF> FoloniumOverviewEffect::layoutTabRects(int count, const QRectF &area, qreal gap) const
{
    QVector<QRectF> rects;
    if (count <= 0 || !area.isValid()) {
        return rects;
    }

    if (m_layoutStyle != QStringLiteral("grid")) {
        // A clock ring, but with much smaller cards than window/desktop cells:
        // tab cards should read like pills, not full previews.
        constexpr qreal kPi = 3.14159265358979323846;
        const QPointF center = area.center();
        if (count == 1) {
            const qreal w = std::min(area.width() * 0.30, 340.0);
            const qreal h = 58.0;
            rects.append(QRectF(center.x() - w / 2, center.y() - h / 2, w, h));
            return rects;
        }
        const qreal margin = std::max(0.0, gap);
        const qreal radiusX = std::max(0.0, area.width() * 0.5 - margin) * 0.66;
        const qreal radiusY = std::max(0.0, area.height() * 0.5 - margin) * 0.66;
        const qreal cardW = std::min(area.width() * 0.22, area.width() * 1.60 / count);
        const qreal cardH = 58.0;
        for (int i = 0; i < count; ++i) {
            const qreal angle = -kPi / 2.0 + 2.0 * kPi * i / count;
            rects.append(QRectF(center.x() + radiusX * std::cos(angle) - cardW / 2.0,
                                center.y() + radiusY * std::sin(angle) - cardH / 2.0,
                                cardW, cardH));
        }
        return rects;
    }

    const int columns = count <= 2 ? count : (count <= 6 ? 3 : 4);
    const int rows = (count + columns - 1) / columns;
    const qreal padding = std::max(0.0, gap);
    const qreal availableW = std::max(1.0, area.width() - 2.0 * padding);
    const qreal cardW = std::min(330.0, (availableW - (columns - 1) * padding) / columns);
    const qreal cardH = 58.0;
    const qreal totalW = columns * cardW + (columns - 1) * padding;
    const qreal totalH = rows * cardH + (rows - 1) * padding;
    const qreal startX = area.x() + (area.width() - totalW) / 2;
    const qreal startY = area.y() + (area.height() - totalH) / 2;
    for (int i = 0; i < count; ++i) {
        const int column = i % columns;
        const int row = i / columns;
        rects.append(QRectF(startX + column * (cardW + padding),
                            startY + row * (cardH + padding), cardW, cardH));
    }
    return rects;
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
        m_fromLayout.clear();
        m_desktopCells.clear();
        m_sharedCellRect = QRectF();
        m_rects.clear();
        Q_EMIT layoutChanged();
        return;
    }
    const QRectF screen = screenRectOf(const_cast<LogicalOutput *>(activeScreen));
    const QList<VirtualDesktop *> desktops = effects->desktops();
    VirtualDesktop *current = effects->currentDesktop();

    const bool allActivities = m_level >= 3;
    QHash<VirtualDesktop *, QList<EffectWindow *>> grouped;
    QHash<QString, QHash<VirtualDesktop *, QList<EffectWindow *>>> activityGrouped;
    QList<EffectWindow *> sharedWindows;
    for (EffectWindow *window : effects->stackingOrder()) {
        if (!eligible(window, allActivities)) {
            continue;
        }
        // Windows on every desktop belong to no single cell. At level 2 and
        // up they go to the centre cell (mapped after the desktop/activity
        // cells below); at the activity level only windows that are also on
        // every activity qualify, the rest still belong to their activity.
        const bool shared = m_level >= 2 && m_sharedCenter && window->isOnAllDesktops()
            && (!allActivities || window->activities().isEmpty());
        if (shared) {
            sharedWindows.append(window);
            continue;
        }
        if (allActivities) {
            VirtualDesktop *desktop = desktopFor(window, desktops);
            if (!desktop) {
                continue;
            }
            const QString activity = window->activities().isEmpty()
                ? effects->currentActivity()
                : window->activities().first();
            activityGrouped[activity][desktop].append(window);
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
    QVariantMap activityCells;
    QVariantList activityList;
    QVariantList activityDesktopList;
    QHash<QString, QRectF> rects;

    auto mapWindowInto = [&](EffectWindow *window, const QRectF &target) {
        QRectF mapped = target;
        const qreal insetX = std::max(qreal(m_windowGap), mapped.width() * 0.02);
        const qreal insetY = std::max(qreal(m_windowGap), mapped.height() * 0.02);
        mapped.adjust(insetX, insetY, -insetX, -insetY);
        if (mapped.width() <= 0 || mapped.height() <= 0) {
            return;
        }
        const QString id = window->internalId().toString();
        layout.insert(id, QVariantList{mapped.x(), mapped.y(), mapped.width(), mapped.height()});
        rects.insert(id, mapped);
    };

    // Maps a desktop's windows into one cell. Minimized windows get a compact
    // shelf at the bottom instead of overlapping the expanded active window.
    auto mapDesktopWindows = [&](const QList<EffectWindow *> &windows, const QRectF &cell) {
        QList<EffectWindow *> active;
        QList<EffectWindow *> minimized;
        for (EffectWindow *window : windows) {
            if (window->isMinimized()) {
                minimized.append(window);
            } else {
                active.append(window);
            }
        }

        if (minimized.isEmpty()) {
            const auto source = sourceRectsFor(windows, screen, screen);
            const qreal scale = cell.width() / screen.width();
            for (EffectWindow *window : windows) {
                const QRectF r = source.value(window);
                QRectF mapped(cell.x() + (r.x() - screen.x()) * scale,
                              cell.y() + (r.y() - screen.y()) * scale,
                              r.width() * scale, r.height() * scale);
                mapWindowInto(window, mapped.intersected(cell));
            }
            return;
        }

        const bool hasActive = !active.isEmpty();
        const qreal shelfHeight = hasActive
            ? std::clamp(cell.height() * 0.26, 56.0, 120.0)
            : cell.height();
        const QRectF activeArea(cell.x(), cell.y(), cell.width(),
                                std::max(0.0, cell.height() - shelfHeight));
        const QRectF shelf(cell.x(), cell.y() + cell.height() - shelfHeight,
                           cell.width(), shelfHeight);

        if (hasActive) {
            const auto source = sourceRectsFor(active, screen, screen);
            const qreal scale = activeArea.width() / screen.width();
            for (EffectWindow *window : active) {
                const QRectF r = source.value(window);
                QRectF mapped(activeArea.x() + (r.x() - screen.x()) * scale,
                              activeArea.y() + (r.y() - screen.y()) * scale,
                              r.width() * scale, r.height() * scale);
                mapWindowInto(window, mapped.intersected(activeArea));
            }
        }

        const int count = minimized.size();
        const qreal gap = 4.0;
        const int columns = std::min(count, std::max(1, int(shelf.width() / std::max(1.0, shelfHeight * 0.75))));
        const int rows = (count + columns - 1) / columns;
        const qreal tileW = std::max(1.0, (shelf.width() - (columns - 1) * gap) / columns);
        const qreal tileH = std::max(1.0, (shelf.height() - (rows - 1) * gap) / rows);
        for (int i = 0; i < count; ++i) {
            const int column = i % columns;
            const int row = i / columns;
            const QRectF tile(shelf.x() + column * (tileW + gap),
                              shelf.y() + row * (tileH + gap),
                              tileW, tileH);
            mapWindowInto(minimized[i], tile);
        }
    };

    if (m_level >= 3) {
        const QString currentActivity = effects->currentActivity();
        QStringList all = m_activityConsumer.activities();
        if (all.isEmpty() && !currentActivity.isEmpty()) {
            all.append(currentActivity);
        }

        // Only activities that actually hold windows get a cell. Starting the
        // gesture from an empty activity must not reserve space for it.
        QList<QString> populated;
        for (const QString &id : all) {
            if (!activityGrouped.value(id).isEmpty()) {
                populated.append(id);
            }
        }

        QVector<QRectF> cellRects = layoutRects(populated.size(), screen, m_padding);
        if (!sharedWindows.isEmpty() && populated.size() != 1) {
            shrinkCellsAroundShared(cellRects, sharedCellRect(screen, sharedWindows.size()));
        }

        for (int i = 0; i < populated.size(); ++i) {
            const QString &activity = populated[i];
            const QRectF cell = cellRects.value(i);
            activityCells.insert(activity, QVariantList{cell.x(), cell.y(), cell.width(), cell.height()});

            KActivities::Info info(activity);
            QVariantMap item;
            item.insert(QStringLiteral("id"), activity);
            item.insert(QStringLiteral("name"),
                        info.name().isEmpty() ? QStringLiteral("Activity") : info.name());
            item.insert(QStringLiteral("current"), activity == currentActivity);
            activityList.append(item);

            const auto perDesktop = activityGrouped.value(activity);
            QList<VirtualDesktop *> activityDesktops;
            for (VirtualDesktop *desktop : desktops) {
                if (!perDesktop.value(desktop).isEmpty()) {
                    activityDesktops.append(desktop);
                }
            }
            if (activityDesktops.isEmpty()) {
                continue;
            }

            // Several desktops can belong to one activity. Lay them out as a
            // compact nested grid inside the activity cell so state 3 really
            // shows every desktop instead of only the current one.
            const qreal topInset = std::min(cell.height() * 0.12, 32.0);
            const QRectF inner(cell.x() + 4, cell.y() + topInset,
                               std::max(1.0, cell.width() - 8),
                               std::max(1.0, cell.height() - topInset - 4));
            const int desktopCount = activityDesktops.size();
            const int columns = desktopCount <= 2 ? std::max(1, desktopCount) : (desktopCount <= 4 ? 2 : 3);
            const int rows = (desktopCount + columns - 1) / columns;
            const qreal gap = 4.0;
            const qreal subW = std::max(1.0, (inner.width() - (columns - 1) * gap) / columns);
            const qreal subH = std::max(1.0, (inner.height() - (rows - 1) * gap) / rows);

            for (int d = 0; d < activityDesktops.size(); ++d) {
                VirtualDesktop *desktop = activityDesktops[d];
                const int column = d % columns;
                const int row = d / columns;
                const QRectF subCell(inner.x() + column * (subW + gap),
                                     inner.y() + row * (subH + gap),
                                     subW, subH);

                QVariantMap desktopItem;
                desktopItem.insert(QStringLiteral("activity"), activity);
                desktopItem.insert(QStringLiteral("desktop"), desktop->id());
                desktopItem.insert(QStringLiteral("number"), desktop->x11DesktopNumber());
                desktopItem.insert(QStringLiteral("currentActivity"), activity == currentActivity);
                desktopItem.insert(QStringLiteral("currentDesktop"), desktop == current);
                desktopItem.insert(QStringLiteral("x"), subCell.x());
                desktopItem.insert(QStringLiteral("y"), subCell.y());
                desktopItem.insert(QStringLiteral("w"), subCell.width());
                desktopItem.insert(QStringLiteral("h"), subCell.height());
                activityDesktopList.append(desktopItem);

                const QList<EffectWindow *> windows = perDesktop.value(desktop);
                if (windows.isEmpty()) {
                    continue;
                }
                mapDesktopWindows(windows, subCell);
            }
        }
    } else if (m_level >= 2) {
        // Empty desktops are not useful in an overview and they steal space
        // from the ones that have windows -- including the current desktop
        // when the gesture starts from an empty one.
        QList<VirtualDesktop *> populated;
        for (VirtualDesktop *desktop : desktops) {
            if (!grouped.value(desktop).isEmpty()) {
                populated.append(desktop);
            }
        }

        // A monocle desktop is a stack of full-screen windows. Give every
        // window in that stack its own desktop-sized cell, so the radial view
        // shows them separately even before the user zooms into the desktop.
        struct DesktopItem {
            VirtualDesktop *desktop;
            QList<EffectWindow *> windows;
            bool monocleWindow;
            bool fitWindow = false;
        };
        QList<DesktopItem> items;
        for (VirtualDesktop *desktop : populated) {
            const QList<EffectWindow *> windows = grouped.value(desktop);
            QList<EffectWindow *> monocle = monocleGroupFor(windows, screen);
            // Any monocle stack promotes the whole desktop: every window gets
            // its own cell, including windows outside the stack itself (a
            // fixed-size mirror like scrcpy), which would otherwise hide
            // behind the stacked full-screen windows in one shared cell.
            const bool promoted = monocle.size() >= 2;
            if (promoted) {
                stableWindowOrder(monocle);
                for (EffectWindow *window : monocle) {
                    items.append(DesktopItem{desktop, QList<EffectWindow *>{window}, true});
                }
                for (EffectWindow *window : windows) {
                    if (!monocle.contains(window)) {
                        items.append(DesktopItem{desktop, QList<EffectWindow *>{window}, false, true});
                    }
                }
            } else {
                items.append(DesktopItem{desktop, windows, false});
            }
        }

        QVector<QRectF> cellRects = layoutRects(items.size(), screen, m_padding);
        if (!sharedWindows.isEmpty() && items.size() != 1) {
            // With a single desktop cell there is nowhere to shrink away to:
            // the cell keeps its full size and the shared windows overlay its
            // centre. With several cells, shrink the ones under the centre.
            shrinkCellsAroundShared(cellRects, sharedCellRect(screen, sharedWindows.size()));
        }

        for (int i = 0; i < items.size(); ++i) {
            const DesktopItem &item = items[i];
            const QRectF cell = cellRects.value(i);

            QVariantList desktopCells = cells.value(item.desktop->id()).toList();
            desktopCells.append(QVariantList{cell.x(), cell.y(), cell.width(), cell.height()});
            cells.insert(item.desktop->id(), desktopCells);

            if (item.monocleWindow) {
                mapWindowInto(item.windows.first(), cell);
                continue;
            }

            if (item.fitWindow) {
                // A promoted window outside the stack keeps its own aspect
                // (e.g. a portrait scrcpy mirror) fitted inside its cell.
                EffectWindow *window = item.windows.first();
                const QRectF src = rectFor(window);
                if (src.width() > 0 && src.height() > 0) {
                    qreal w = cell.width();
                    qreal h = w * src.height() / src.width();
                    if (h > cell.height()) {
                        h = cell.height();
                        w = h * src.width() / src.height();
                    }
                    mapWindowInto(window, QRectF(cell.x() + (cell.width() - w) / 2.0,
                                                 cell.y() + (cell.height() - h) / 2.0,
                                                 w, h));
                }
                continue;
            }

            if (item.windows.isEmpty()) {
                continue;
            }
            mapDesktopWindows(item.windows, cell);
        }
    } else {
        const QList<EffectWindow *> windows = grouped.value(current);
        if (!windows.isEmpty()) {
            if (m_layoutStyle == QStringLiteral("grid")) {
                const QRectF area(screen.x() + screen.width() * 0.05,
                                  screen.y() + screen.height() * 0.08,
                                  screen.width() * 0.90,
                                  screen.height() * 0.84);
                const auto source = sourceRectsFor(windows, screen, area);
                for (EffectWindow *window : windows) {
                    const QRectF r = source.value(window);
                    const qreal insetX = std::max(qreal(m_windowGap), r.width() * 0.02);
                    const qreal insetY = std::max(qreal(m_windowGap), r.height() * 0.02);
                    const QRectF inset = r.adjusted(insetX, insetY, -insetX, -insetY);
                    if (inset.width() <= 0 || inset.height() <= 0) {
                        continue;
                    }
                    const QString id = window->internalId().toString();
                    layout.insert(id, QVariantList{inset.x(), inset.y(), inset.width(), inset.height()});
                    rects.insert(id, inset);
                }
            } else {
                const QVector<QRectF> windowRects = layoutRects(windows.size(), screen, m_padding);
                for (int i = 0; i < windows.size() && i < windowRects.size(); ++i) {
                    const QRectF r = windowRects[i];
                    const qreal insetX = std::max(qreal(m_windowGap), r.width() * 0.02);
                    const qreal insetY = std::max(qreal(m_windowGap), r.height() * 0.02);
                    const QRectF inset = r.adjusted(insetX, insetY, -insetX, -insetY);
                    if (inset.width() <= 0 || inset.height() <= 0) {
                        continue;
                    }
                    const QString id = windows[i]->internalId().toString();
                    layout.insert(id, QVariantList{inset.x(), inset.y(), inset.width(), inset.height()});
                    rects.insert(id, inset);
                }
            }
        }
    }

    // Windows on every desktop get the centre cell, mapped after the
    // desktop/activity cells so nothing else covers them. Each keeps its own
    // aspect, fitted inside its slot like a promoted monocle window.
    m_sharedCellRect = QRectF();
    if (!sharedWindows.isEmpty()) {
        const QRectF box = sharedCellRect(screen, sharedWindows.size());
        if (box.isValid()) {
            m_sharedCellRect = box;
            QList<EffectWindow *> ordered = sharedWindows;
            stableWindowOrder(ordered);
            const QVector<QRectF> slotRects = monocleRects(ordered.size(), box, 12.0);
            for (int i = 0; i < ordered.size() && i < slotRects.size(); ++i) {
                EffectWindow *window = ordered[i];
                const QRectF slot = slotRects[i];
                const QRectF src = rectFor(window);
                if (src.width() > 0 && src.height() > 0) {
                    qreal w = slot.width();
                    qreal h = w * src.height() / src.width();
                    if (h > slot.height()) {
                        h = slot.height();
                        w = h * src.width() / src.height();
                    }
                    mapWindowInto(window, QRectF(slot.x() + (slot.width() - w) / 2.0,
                                                 slot.y() + (slot.height() - h) / 2.0,
                                                 w, h));
                } else {
                    mapWindowInto(window, slot);
                }
            }
        }
    }

    m_layout = layout;
    m_desktopCells = cells;
    m_activityCells = activityCells;
    m_activityList = activityList;
    m_activityDesktopList = activityDesktopList;
    m_rects = rects;
    Q_EMIT layoutChanged();
}

void FoloniumOverviewEffect::anchorPointer()
{
    const LogicalOutput *activeScreen = effects->activeScreen();
    const QRectF screen = screenRectOf(const_cast<LogicalOutput *>(activeScreen));
    m_velocity = QPointF();
    if (m_tabMode && m_selectedTab >= 0 && m_selectedTab < m_tabRects.size()) {
        m_pointer = m_tabRects[m_selectedTab].center();
    } else if (m_rects.contains(m_selectedId)) {
        m_pointer = m_rects.value(m_selectedId).center();
    } else if (!m_rects.isEmpty()) {
        m_pointer = m_rects.constBegin().value().center();
    } else {
        m_pointer = screen.center();
    }
}

void FoloniumOverviewEffect::moveFocusBy(const QPointF &delta)
{
    if (!m_open || delta.isNull()) {
        return;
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

    if (m_tabMode) {
        selectTabAtPointer();
        return;
    }
    selectWindowAtPointer();
}

QString FoloniumOverviewEffect::windowAtPointer() const
{
    if (m_rects.isEmpty()) {
        return QString();
    }

    qreal maxArea = 1.0;
    for (auto it = m_rects.cbegin(); it != m_rects.cend(); ++it) {
        maxArea = std::max(maxArea, it.value().width() * it.value().height());
    }

    QString best;
    qreal bestScore = std::numeric_limits<qreal>::max();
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
        const qreal area = std::max(1.0, rect.width() * rect.height());

        // Small windows get a larger gravity: they are easier to acquire and,
        // once selected, they resist being handed over to a large neighbour.
        // The current window gets the stronger hold term.
        const qreal areaRatio = maxArea / area;
        const qreal importance = std::clamp(6.0 + 10.0 * (areaRatio - 1.0), 6.0, 48.0);
        const bool current = it.key() == m_selectedId;
        const qreal allDesktopsBias = m_level >= 2 ? kState2SmallBias : 1.0;
        const qreal rawBonus = importance * (current ? kSmallWindowHold : kSmallWindowAcquire) * allDesktopsBias;
        const qreal sizeCap = std::max(6.0, (current ? 0.9 : 0.6) *
                                           std::min(rect.width(), rect.height()) * allDesktopsBias);
        const qreal score = distance - std::min(rawBonus, sizeCap);

        if (score < bestScore - 0.01 || (std::abs(score - bestScore) <= 0.01 && area < bestArea)) {
            bestScore = score;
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

void FoloniumOverviewEffect::setSelected(const QString &id)
{
    if (m_selectedId == id) {
        return;
    }
    m_selectedId = id;
    if (m_open && !m_tabMode) {
        m_selectionMoved = true;
    }
    Q_EMIT selectedChanged();
    if (m_open && !m_tabMode && m_tabPrefetchTimer) {
        m_tabPrefetchTimer->start();
    }
    effects->addRepaintFull();
}

int FoloniumOverviewEffect::tabWindowWidth() const
{
    if (EffectWindow *window = effects->findWindow(QUuid(m_tabWindowId))) {
        return int(window->frameGeometry().width());
    }
    return 0;
}

int FoloniumOverviewEffect::tabWindowHeight() const
{
    if (EffectWindow *window = effects->findWindow(QUuid(m_tabWindowId))) {
        return int(window->frameGeometry().height());
    }
    return 0;
}

void FoloniumOverviewEffect::enterTabMode()
{
    if (m_tabMode || m_gestureMode == QStringLiteral("single")) {
        return;
    }
    EffectWindow *window = effects->findWindow(QUuid(m_selectedId));
    if (!window) {
        return;
    }
    const QString windowId = window->internalId().toString();
    // An empty cached list may be stale (accessibility can come up late).
    // Retry in the background instead of blocking this window's tabs forever.
    if (m_tabCache.contains(windowId) && m_tabCache.value(windowId).isEmpty()) {
        m_tabCache.remove(windowId);
        requestTabs(window);
        return;
    }

    m_tabMode = true;
    m_tabWindowId = windowId;
    m_tabAppIcon = window->window() ? window->window()->resourceClass() : QString();
    m_tabRects.clear();
    m_selectedTab = 0;

    if (m_tabCache.contains(windowId)) {
        m_tabs = m_tabCache.value(windowId);
        layoutTabs();
        if (m_tabs.isEmpty()) {
            exitTabMode();
            return;
        }
        Q_EMIT tabsChanged();
    } else {
        m_tabs.clear();
        Q_EMIT tabsChanged();
    }

    // Refresh in the background; the cached list is used immediately so the
    // preview appears without waiting for AT-SPI.
    requestTabs(window);
    effects->addRepaintFull();
}

void FoloniumOverviewEffect::exitTabMode()
{
    if (!m_tabMode) {
        return;
    }
    m_tabMode = false;
    m_tabs.clear();
    m_tabRects.clear();
    m_selectedTab = 0;
    m_tabWindowId.clear();
    m_tabAppIcon.clear();
    if (m_tabActivateTimer) {
        m_tabActivateTimer->stop();
    }
    if (m_tabProcess) {
        m_tabProcess->kill();
        m_tabProcess->deleteLater();
        m_tabProcess = nullptr;
    }
    m_tabRequestWindowId.clear();
    Q_EMIT tabsChanged();
    anchorPointer();
    effects->addRepaintFull();
}

void FoloniumOverviewEffect::requestTabs(EffectWindow *window)
{
    if (!window) {
        return;
    }
    const QString path = tabProviderPath();
    if (path.isEmpty()) {
        return;
    }
    const QString windowId = window->internalId().toString();
    if (m_tabProcess && m_tabRequestWindowId == windowId) {
        return;
    }
    if (m_tabProcess) {
        m_tabProcess->kill();
        m_tabProcess->deleteLater();
        m_tabProcess = nullptr;
    }

    auto *process = new QProcess(this);
    m_tabProcess = process;
    m_tabRequestWindowId = windowId;
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, process, windowId](int, QProcess::ExitStatus) {
                if (process != m_tabProcess) {
                    return;
                }
                m_tabProcess = nullptr;
                m_tabRequestWindowId.clear();
                process->deleteLater();

                const QByteArray output = process->readAllStandardOutput();
                QJsonParseError error;
                const QJsonDocument document = QJsonDocument::fromJson(output, &error);
                if (error.error != QJsonParseError::NoError || !document.isArray()) {
                    return;
                }

                QVariantList tabs;
                const QJsonArray array = document.array();
                for (const QJsonValue &value : array) {
                    const QJsonObject object = value.toObject();
                    QVariantMap tab;
                    tab.insert(QStringLiteral("index"), object.value(QStringLiteral("index")).toInt());
                    tab.insert(QStringLiteral("title"), object.value(QStringLiteral("title")).toString());
                    tab.insert(QStringLiteral("active"), object.value(QStringLiteral("active")).toBool());
                    tab.insert(QStringLiteral("icon"), object.value(QStringLiteral("icon")).toString());
                    tab.insert(QStringLiteral("media"), object.value(QStringLiteral("media")).toBool());
                    tab.insert(QStringLiteral("pbi_id"), object.value(QStringLiteral("pbi_id")).toString());
                    tabs.append(tab);
                }
                m_tabCache.insert(windowId, tabs);

                if (!m_tabMode || m_tabWindowId != windowId) {
                    return;
                }
                if (tabs.isEmpty()) {
                    exitTabMode();
                    return;
                }
                m_tabs = tabs;
                layoutTabs();
                Q_EMIT tabsChanged();
                effects->addRepaintFull();
            });

    const QRectF frame = window->frameGeometry();
    process->start(path, {QStringLiteral("--pid"), QString::number(window->pid()),
                          QStringLiteral("--title"), window->caption(),
                          QStringLiteral("--class"),
                          window->window() ? window->window()->resourceClass() : QString(),
                          QStringLiteral("--x"), QString::number(int(frame.x())),
                          QStringLiteral("--y"), QString::number(int(frame.y())),
                          QStringLiteral("--w"), QString::number(int(frame.width())),
                          QStringLiteral("--h"), QString::number(int(frame.height()))});
}

void FoloniumOverviewEffect::layoutTabs()
{
    if (m_tabs.isEmpty()) {
        return;
    }
    const LogicalOutput *activeScreen = effects->activeScreen();
    const QRectF screen = screenRectOf(const_cast<LogicalOutput *>(activeScreen));
    const int count = m_tabs.size();
    const QVector<QRectF> tabRects = layoutTabRects(count, screen, m_padding);

    int active = 0;
    m_tabRects.clear();
    for (int i = 0; i < m_tabs.size(); ++i) {
        QVariantMap tab = m_tabs[i].toMap();
        if (tab.value(QStringLiteral("active")).toBool()) {
            active = i;
        }
        const QRectF rect = tabRects.value(i);
        m_tabRects.append(rect);
        tab.insert(QStringLiteral("x"), rect.x());
        tab.insert(QStringLiteral("y"), rect.y());
        tab.insert(QStringLiteral("w"), rect.width());
        tab.insert(QStringLiteral("h"), rect.height());
        m_tabs[i] = tab;
    }
    m_selectedTab = std::clamp(active, 0, int(m_tabs.size()) - 1);
    if (m_selectedTab >= 0 && m_selectedTab < m_tabRects.size()) {
        m_pointer = m_tabRects[m_selectedTab].center();
    }
    m_velocity = QPointF();
}

void FoloniumOverviewEffect::selectTabAtPointer()
{
    if (m_tabRects.isEmpty()) {
        return;
    }
    int best = 0;
    qreal bestDistance = std::numeric_limits<qreal>::max();
    for (int i = 0; i < m_tabRects.size(); ++i) {
        const QRectF &rect = m_tabRects[i];
        const qreal dx = m_pointer.x() < rect.left()
            ? rect.left() - m_pointer.x()
            : (m_pointer.x() > rect.right() ? m_pointer.x() - rect.right() : 0.0);
        const qreal dy = m_pointer.y() < rect.top()
            ? rect.top() - m_pointer.y()
            : (m_pointer.y() > rect.bottom() ? m_pointer.y() - rect.bottom() : 0.0);
        const qreal distance = std::hypot(dx, dy);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }
    if (best != m_selectedTab) {
        m_selectedTab = best;
        Q_EMIT tabsChanged();
        if (m_tabActivateTimer) {
            m_tabActivateTimer->start();
        }
        effects->addRepaintFull();
    }
}

void FoloniumOverviewEffect::requestActivateTab(int index)
{
    if (index < 0 || index >= m_tabs.size()) {
        return;
    }

    // Plasma Browser Integration can activate the matched tab directly, which
    // avoids spawning the AT-SPI helper for every switch.
    const QString pbiId = m_tabs[index].toMap().value(QStringLiteral("pbi_id")).toString();
    if (!pbiId.isEmpty()) {
        QDBusMessage message = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.plasma.browser_integration"),
            QStringLiteral("/TabsRunner"),
            QStringLiteral("org.kde.krunner1"),
            QStringLiteral("Run"));
        message << pbiId << QString();
        QDBusConnection::sessionBus().asyncCall(message);
        return;
    }

    EffectWindow *window = effects->findWindow(QUuid(m_tabWindowId));
    if (!window) {
        return;
    }
    const QString path = tabProviderPath();
    if (path.isEmpty()) {
        return;
    }
    const QRectF frame = window->frameGeometry();

    // Keep one AT-SPI helper alive for activation. Spawning Python and loading
    // gi for every tab is by far the largest part of the switch delay.
    if (!m_tabActivateServer) {
        m_tabActivateServer = new QProcess(this);
        m_tabActivateServer->setStandardOutputFile(QProcess::nullDevice());
        m_tabActivateServer->setStandardErrorFile(QProcess::nullDevice());
        connect(m_tabActivateServer, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, [this](int, QProcess::ExitStatus) {
                    if (m_tabActivateServer) {
                        m_tabActivateServer->deleteLater();
                        m_tabActivateServer = nullptr;
                    }
                });
        m_tabActivateServer->start(path, {QStringLiteral("--serve")});
    }

    if (m_tabActivateServer && m_tabActivateServer->state() == QProcess::Running) {
        QJsonObject request;
        request.insert(QStringLiteral("pid"), window->pid());
        request.insert(QStringLiteral("title"), window->caption());
        request.insert(QStringLiteral("x"), frame.x());
        request.insert(QStringLiteral("y"), frame.y());
        request.insert(QStringLiteral("w"), frame.width());
        request.insert(QStringLiteral("h"), frame.height());
        request.insert(QStringLiteral("index"), index);
        QByteArray line = QJsonDocument(request).toJson(QJsonDocument::Compact);
        line.append('\n');
        m_tabActivateServer->write(line);
        return;
    }

    // The server is still starting (or just died); use a one-shot helper for
    // this switch and let the server take over next time.
    QProcess::startDetached(path, {QStringLiteral("--pid"), QString::number(window->pid()),
                                   QStringLiteral("--title"), window->caption(),
                                   QStringLiteral("--x"), QString::number(int(frame.x())),
                                   QStringLiteral("--y"), QString::number(int(frame.y())),
                                   QStringLiteral("--w"), QString::number(int(frame.width())),
                                   QStringLiteral("--h"), QString::number(int(frame.height())),
                                   QStringLiteral("--activate"), QString::number(index)});
}

void FoloniumOverviewEffect::warpToWindow(EffectWindow *window)
{
    if (!m_warpPointer || !window || !input() || !input()->pointer()) {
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
        // Activating a minimized window unminimizes it in KWin. Minimized
        // windows (including parked scratchpad windows) are eligible for the
        // overview when the settings allow them, and their stale frame
        // geometry must never make them the monocle target: pinching out over
        // their old rect would randomly pop them back up. The shortcut below
        // does not need a focused window to find the display, so skipping
        // them is safe.
        if (window->isMinimized() || m_scratchpadIds.contains(window->internalId().toString())) {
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
    if (target && !target->isMinimized()) {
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
