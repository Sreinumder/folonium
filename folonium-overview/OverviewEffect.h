// A gesture-first overview with two pinch levels.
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

public:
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
    bool quickSwitch() const { return m_quickSwitch; }
    QVariantMap quickNeighbours() const { return m_quickNeighbours; }

    void pinchGestureBegin(PointerPinchGestureBeginEvent *event) override;
    void pinchGestureUpdate(PointerPinchGestureUpdateEvent *event) override;
    void pinchGestureEnd(PointerPinchGestureEndEvent *event) override;
    void pinchGestureCancelled(PointerPinchGestureCancelEvent *event) override;

Q_SIGNALS:
    void progressChanged();
    void zoomChanged();
    void levelChanged();
    void layoutChanged();
    void selectedChanged();
    void quickSwitchChanged();

private:
    void startOverview();
    void closeOverview(bool commit);
    void startProgress(qreal target);
    void animationFinished();
    void setLevel(int level);
    void rebuildLayout();
    void selectNeighbour(int dx, int dy);
    void setSelected(const QString &id);
    void enterQuickSwitch();
    void quickStep(int dx, int dy);
    QString neighbourId(int dx, int dy) const;
    void refreshQuickNeighbours();
    void toggleMonocleUnderCursor();
    void warpToWindow(EffectWindow *window);
    bool eligible(EffectWindow *window) const;
    QRectF rectFor(EffectWindow *window) const;
    VirtualDesktop *desktopFor(EffectWindow *window, const QList<VirtualDesktop *> &desktops) const;

    bool m_gesture = false;
    bool m_open = false;
    bool m_monocleGesture = false;
    bool m_commitOnClose = false;
    bool m_quickSwitch = false;
    int m_level = 0;
    QPointF m_move;
    qreal m_progress = 0.0;
    QVariantMap m_layout;
    QVariantMap m_desktopCells;
    QHash<QString, QRectF> m_rects;
    QString m_selectedId;
    QVariantMap m_quickNeighbours;
    QVariantAnimation *m_animation = nullptr;
};

}
