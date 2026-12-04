// SPDX-License-Identifier: MIT
#include "OverviewEffect.h"

#include <effect/effecthandler.h>
#include <effect/effectwindow.h>
#include <input.h>
#include <input_event.h>
#include <window.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QTimer>
#include <QUuid>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>
#include <limits>

namespace KWin
{

namespace
{
constexpr int kFingers = 3;
constexpr qreal kOpenScale = 0.94;   // cumulative contraction that starts the overview
constexpr qreal kMoveStep = 36.0;    // touchpad travel for one neighbour step
constexpr int kAnimationMs = 220;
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
            m_open = false;
            m_animation->stop();
            m_progress = 0;
            Q_EMIT progressChanged();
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
    return 1.0 - 0.38 * std::clamp(m_progress, 0.0, 1.0);
}

void FoloniumOverviewEffect::pinchGestureBegin(PointerPinchGestureBeginEvent *event)
{
    if (event->fingerCount != kFingers || effects->isScreenLocked()) {
        return;
    }
    if (effects->hasActiveFullScreenEffect() && effects->activeFullScreenEffect() != this) {
        return;
    }
    m_gesture = true;
    m_move = QPointF();
    if (isRunning()) {
        // A second pinch during the close animation opens it again from where
        // it is; keep the selection so the gesture feels continuous.
        m_open = true;
        startProgress(1.0);
    }
}

void FoloniumOverviewEffect::pinchGestureUpdate(PointerPinchGestureUpdateEvent *event)
{
    if (!m_gesture) {
        return;
    }
    if (!m_open) {
        if (event->scale >= kOpenScale) {
            return;
        }
        startOverview();
        return;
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
    selectNeighbour(dx, dy);
}

void FoloniumOverviewEffect::pinchGestureEnd(PointerPinchGestureEndEvent *)
{
    if (!m_gesture) {
        return;
    }
    m_gesture = false;
    m_move = QPointF();
    if (m_open) {
        closeOverview(true);
    }
}

void FoloniumOverviewEffect::pinchGestureCancelled(PointerPinchGestureCancelEvent *)
{
    if (!m_gesture) {
        return;
    }
    m_gesture = false;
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
    rebuildLayout();
    if (m_rects.isEmpty()) {
        return;
    }

    const QString active = effects->activeWindow() ? effects->activeWindow()->internalId().toString() : QString();
    m_selectedId = m_rects.contains(active) ? active : m_rects.constBegin().key();
    Q_EMIT selectedChanged();

    m_commitOnClose = false;
    m_open = true;
    setRunning(true);
    if (!isRunning()) {
        m_open = false;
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

void FoloniumOverviewEffect::animationFinished()
{
    if (m_progress >= 0.999) {
        m_progress = 1.0;
        Q_EMIT progressChanged();
        return;
    }
    if (m_progress <= 0.001) {
        m_progress = 0.0;
        Q_EMIT progressChanged();
        if (m_commitOnClose && !m_selectedId.isEmpty()) {
            if (EffectWindow *window = effects->findWindow(QUuid(m_selectedId))) {
                if (window != effects->activeWindow()) {
                    if (window->isMinimized()) {
                        window->setMinimized(false);
                    }
                    effects->activateWindow(window);
                }
            }
        }
        m_commitOnClose = false;
        setRunning(false);
        m_layout.clear();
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
    if (!window->isOnCurrentDesktop() || !window->isOnCurrentActivity()) {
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

void FoloniumOverviewEffect::rebuildLayout()
{
    QVariantMap layout;
    QHash<QString, QRectF> rects;
    for (EffectWindow *window : effects->stackingOrder()) {
        if (!eligible(window)) {
            continue;
        }
        const QRectF rect = rectFor(window);
        if (rect.width() < 1 || rect.height() < 1) {
            continue;
        }
        const QString id = window->internalId().toString();
        layout.insert(id, QVariantList{rect.x(), rect.y(), rect.width(), rect.height()});
        rects.insert(id, rect);
    }
    m_layout = layout;
    m_rects = rects;
    Q_EMIT layoutChanged();
}

void FoloniumOverviewEffect::selectNeighbour(int dx, int dy)
{
    if (m_rects.isEmpty()) {
        return;
    }
    if (!m_rects.contains(m_selectedId)) {
        const QString active = effects->activeWindow() ? effects->activeWindow()->internalId().toString() : QString();
        m_selectedId = m_rects.contains(active) ? active : m_rects.constBegin().key();
        Q_EMIT selectedChanged();
    }
    const QPointF current = m_rects.value(m_selectedId).center();
    QString best;
    qreal bestScore = std::numeric_limits<qreal>::max();
    for (auto it = m_rects.cbegin(); it != m_rects.cend(); ++it) {
        if (it.key() == m_selectedId) {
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
    if (!best.isEmpty()) {
        setSelected(best);
    }
}

void FoloniumOverviewEffect::setSelected(const QString &id)
{
    if (m_selectedId == id) {
        return;
    }
    m_selectedId = id;
    Q_EMIT selectedChanged();
    effects->addRepaintFull();
}

}
