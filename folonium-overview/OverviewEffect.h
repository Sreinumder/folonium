// A gesture-first overview with continuous spatial focus.
// SPDX-License-Identifier: MIT
#pragma once

#include <effect/quickeffect.h>
#include <input_event_spy.h>

#include <QHash>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVariantMap>

class QVariantAnimation;

namespace KWin
{

class EffectWindow;
class VirtualDesktop;

class FoloniumOverviewEffect : public QuickSceneEffect, public InputEventSpy
{
    Q_OBJECT
    Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(qreal zoom READ zoom NOTIFY zoomChanged)
    Q_PROPERTY(int level READ level NOTIFY levelChanged)
    Q_PROPERTY(QVariantMap layout READ layout NOTIFY layoutChanged)
    Q_PROPERTY(QVariantMap desktopCells READ desktopCells NOTIFY layoutChanged)
    Q_PROPERTY(QString selectedId READ selectedId NOTIFY selectedChanged)
    Q_PROPERTY(QVariantMap quickNeighbours READ quickNeighbours NOTIFY selectedChanged)
    Q_PROPERTY(bool quickSwitch READ quickSwitch NOTIFY quickSwitchChanged)
    Q_PROPERTY(QString stateName READ stateName NOTIFY stateChanged)
    // InputActions looks for this property on the active full-screen effect to
    // know that the overview owns the three-finger swipes. Its value is not
    // read, but keeping it accurate is useful for diagnostics.
    Q_PROPERTY(bool overviewGestureInProgress READ overviewGestureInProgress NOTIFY stateChanged)

public:
    enum class State {
        Normal,
        Overview,
        QuickSwitch,
        WindowPickup,
        WindowDropPreview,
    };
    Q_ENUM(State)

    explicit FoloniumOverviewEffect();
    ~FoloniumOverviewEffect() override;

    static bool supported();
    static bool enabledByDefault() { return false; }

    void reconfigure(ReconfigureFlags flags) override;
    int requestedEffectChainPosition() const override;

    qreal progress() const { return m_progress; }
    qreal zoom() const;
    int level() const { return m_level; }
    QVariantMap layout() const { return m_layout; }
    QVariantMap desktopCells() const { return m_desktopCells; }
    QString selectedId() const { return m_selectedId; }
    QVariantMap quickNeighbours() const { return m_quickNeighbours; }
    bool quickSwitch() const { return m_state == State::QuickSwitch; }
    bool overviewGestureInProgress() const { return m_state != State::Normal || m_open || isRunning(); }
    QString stateName() const;

    Q_INVOKABLE void selectWindow(const QString &id);
    Q_INVOKABLE void activateWindow(const QString &id);
    Q_INVOKABLE void exitOverview(bool commit);

    void pinchGestureBegin(PointerPinchGestureBeginEvent *event) override;
    void pinchGestureUpdate(PointerPinchGestureUpdateEvent *event) override;
    void pinchGestureEnd(PointerPinchGestureEndEvent *event) override;
    void pinchGestureCancelled(PointerPinchGestureCancelEvent *event) override;

    void swipeGestureBegin(PointerSwipeGestureBeginEvent *event) override;
    void swipeGestureUpdate(PointerSwipeGestureUpdateEvent *event) override;
    void swipeGestureEnd(PointerSwipeGestureEndEvent *event) override;
    void swipeGestureCancelled(PointerSwipeGestureCancelEvent *event) override;

Q_SIGNALS:
    void progressChanged();
    void zoomChanged();
    void levelChanged();
    void layoutChanged();
    void selectedChanged();
    void quickSwitchChanged();
    void stateChanged();

private:
    void setState(State state);
    void startOverview();
    void persistOverview();
    void closeOverview(bool commit);
    void commitSelection();
    void startProgress(qreal target);
    void animationFinished();
    void setLevel(int level);
    void rebuildLayout();
    void chooseInitialSelection();
    void moveFocusBy(const QPointF &delta, bool allowQuickSwitch);
    void switchDesktopBy(int step);
    void anchorPointer();
    void selectWindowAtPointer();
    QString windowAtPointer() const;
    void setSelected(const QString &id);
    void enterQuickSwitch();
    QString neighbourId(int dx, int dy) const;
    void refreshQuickNeighbours();
    void toggleMonocleUnderCursor();
    void warpToWindow(EffectWindow *window);
    bool eligible(EffectWindow *window) const;
    QRectF rectFor(EffectWindow *window) const;
    VirtualDesktop *desktopFor(EffectWindow *window, const QList<VirtualDesktop *> &desktops) const;

    State m_state = State::Normal;
    bool m_gesture = false;
    bool m_open = false;
    bool m_monocleGesture = false;
    bool m_commitOnClose = false;
    bool m_pinchBeganOpen = false;
    bool m_pinchExit = false;
    bool m_swipe = false;
    int m_level = 0;
    QPointF m_pointer;
    QPointF m_velocity;
    QPointF m_swipeVector;
    int m_swipeAxis = 0;
    qreal m_swipeAccum = 0.0;
    qreal m_progress = 0.0;
    QVariantMap m_layout;
    QVariantMap m_desktopCells;
    QHash<QString, QRectF> m_rects;
    QString m_selectedId;
    QVariantMap m_quickNeighbours;
    QVariantAnimation *m_animation = nullptr;
};

}
