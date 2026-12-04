// A gesture-first window overview: pinch in to open, move while holding to
// choose a neighbouring window, release to focus it.
// SPDX-License-Identifier: MIT
#pragma once

#include <effect/quickeffect.h>
#include <input_event_spy.h>

#include <QHash>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVariantMap>

class QVariantAnimation;

namespace KWin
{

class EffectWindow;

class FoloniumOverviewEffect : public QuickSceneEffect, public InputEventSpy
{
    Q_OBJECT
    Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(qreal zoom READ zoom NOTIFY progressChanged)
    Q_PROPERTY(QVariantMap layout READ layout NOTIFY layoutChanged)
    Q_PROPERTY(QString selectedId READ selectedId NOTIFY selectedChanged)

public:
    explicit FoloniumOverviewEffect();
    ~FoloniumOverviewEffect() override;

    static bool supported();
    static bool enabledByDefault() { return false; }

    void reconfigure(ReconfigureFlags flags) override;
    int requestedEffectChainPosition() const override;

    qreal progress() const { return m_progress; }
    qreal zoom() const;
    QVariantMap layout() const { return m_layout; }
    QString selectedId() const { return m_selectedId; }

    void pinchGestureBegin(PointerPinchGestureBeginEvent *event) override;
    void pinchGestureUpdate(PointerPinchGestureUpdateEvent *event) override;
    void pinchGestureEnd(PointerPinchGestureEndEvent *event) override;
    void pinchGestureCancelled(PointerPinchGestureCancelEvent *event) override;

Q_SIGNALS:
    void progressChanged();
    void layoutChanged();
    void selectedChanged();

private:
    void startOverview();
    void closeOverview(bool commit);
    void startProgress(qreal target);
    void animationFinished();
    void rebuildLayout();
    void selectNeighbour(int dx, int dy);
    void setSelected(const QString &id);
    bool eligible(EffectWindow *window) const;
    QRectF rectFor(EffectWindow *window) const;

    bool m_gesture = false;
    bool m_open = false;
    bool m_commitOnClose = false;
    QPointF m_move;
    qreal m_progress = 0.0;
    QVariantMap m_layout;
    QHash<QString, QRectF> m_rects;
    QString m_selectedId;
    QVariantAnimation *m_animation = nullptr;
};

}
