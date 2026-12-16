// A gesture-first two-level overview with continuous spatial focus.
// SPDX-License-Identifier: MIT
#pragma once

#include <effect/quickeffect.h>
#include <input_event_spy.h>

#include <PlasmaActivities/Consumer>

#include <QHash>
#include <QSet>
#include <QVector>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVariantMap>

class QProcess;
class QTimer;
class QVariantAnimation;

namespace KWin
{

class EffectWindow;
class VirtualDesktop;

class FoloniumOverviewEffect : public QuickSceneEffect, public InputEventSpy
{
    Q_OBJECT
    Q_PROPERTY(bool sceneActive READ sceneActive NOTIFY sceneActiveChanged)
    Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(qreal zoom READ zoom NOTIFY zoomChanged)
    Q_PROPERTY(int level READ level NOTIFY levelChanged)
    Q_PROPERTY(QVariantMap layout READ layout NOTIFY layoutChanged)
    Q_PROPERTY(QVariantMap fromLayout READ fromLayout NOTIFY layoutChanged)
    Q_PROPERTY(QVariantMap desktopCells READ desktopCells NOTIFY layoutChanged)
    Q_PROPERTY(QVariantMap activityCells READ activityCells NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList activityList READ activityList NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList activityDesktopList READ activityDesktopList NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList sharedCell READ sharedCell NOTIFY layoutChanged)
    Q_PROPERTY(QString selectedId READ selectedId NOTIFY selectedChanged)
    Q_PROPERTY(bool tabMode READ tabMode NOTIFY tabsChanged)
    Q_PROPERTY(QVariantList tabs READ tabs NOTIFY tabsChanged)
    Q_PROPERTY(int selectedTab READ selectedTab NOTIFY tabsChanged)
    Q_PROPERTY(QString tabWindowId READ tabWindowId NOTIFY tabsChanged)
    Q_PROPERTY(int tabWindowWidth READ tabWindowWidth NOTIFY tabsChanged)
    Q_PROPERTY(int tabWindowHeight READ tabWindowHeight NOTIFY tabsChanged)
    Q_PROPERTY(QString tabAppIcon READ tabAppIcon NOTIFY tabsChanged)
    Q_PROPERTY(bool showDesktopNumbers READ showDesktopNumbers NOTIFY settingsChanged)
    Q_PROPERTY(bool showWindowTitles READ showWindowTitles NOTIFY settingsChanged)
    Q_PROPERTY(int padding READ padding NOTIFY settingsChanged)
    Q_PROPERTY(int windowGap READ windowGap NOTIFY settingsChanged)

public:
    enum class State {
        Normal,
        Overview,
    };
    Q_ENUM(State)

    explicit FoloniumOverviewEffect();
    ~FoloniumOverviewEffect() override;

    static bool supported();
    static bool enabledByDefault() { return false; }

    void reconfigure(ReconfigureFlags flags) override;
    int requestedEffectChainPosition() const override;

    bool sceneActive() const { return m_sceneActive; }
    qreal progress() const { return m_progress; }
    qreal zoom() const;
    int level() const { return m_level; }
    QVariantMap layout() const { return m_layout; }
    QVariantMap fromLayout() const { return m_fromLayout; }
    QVariantMap desktopCells() const { return m_desktopCells; }
    QVariantMap activityCells() const { return m_activityCells; }
    QVariantList activityList() const { return m_activityList; }
    QVariantList activityDesktopList() const { return m_activityDesktopList; }
    QVariantList sharedCell() const
    {
        if (!m_sharedCellRect.isValid()) {
            return QVariantList();
        }
        return QVariantList{m_sharedCellRect.x(), m_sharedCellRect.y(),
                            m_sharedCellRect.width(), m_sharedCellRect.height()};
    }
    QString selectedId() const { return m_selectedId; }
    bool tabMode() const { return m_tabMode; }
    QVariantList tabs() const { return m_tabs; }
    int selectedTab() const { return m_selectedTab; }
    QString tabWindowId() const { return m_tabWindowId; }
    int tabWindowWidth() const;
    int tabWindowHeight() const;
    QString tabAppIcon() const { return m_tabAppIcon; }
    bool showDesktopNumbers() const { return m_showDesktopNumbers; }
    bool showWindowTitles() const { return m_showWindowTitles; }
    int padding() const { return m_padding; }
    int windowGap() const { return m_windowGap; }

    void pinchGestureBegin(PointerPinchGestureBeginEvent *event) override;
    void pinchGestureUpdate(PointerPinchGestureUpdateEvent *event) override;
    void pinchGestureEnd(PointerPinchGestureEndEvent *event) override;
    void pinchGestureCancelled(PointerPinchGestureCancelEvent *event) override;

Q_SIGNALS:
    void sceneActiveChanged();
    void progressChanged();
    void zoomChanged();
    void levelChanged();
    void layoutChanged();
    void selectedChanged();
    void settingsChanged();
    void tabsChanged();

private:
    void loadSettings();
    void setSceneActive(bool active);
    void setState(State state);
    void startOverview(qreal initialProgress);
    void setProgress(qreal progress);
    void captureRealLayout();
    QHash<EffectWindow *, QRectF> sourceRectsFor(const QList<EffectWindow *> &windows,
                                                 const QRectF &screen,
                                                 const QRectF &monocleArea) const;
    QList<EffectWindow *> monocleGroupFor(const QList<EffectWindow *> &windows,
                                          const QRectF &screen) const;
    QRectF sharedCellRect(const QRectF &screen, int count) const;
    void shrinkCellsAroundShared(QVector<QRectF> &cells, const QRectF &shared) const;
    QVector<QRectF> layoutRects(int count, const QRectF &area, qreal gap) const;
    QVector<QRectF> layoutTabRects(int count, const QRectF &area, qreal gap) const;
    void closeOverview(bool commit);
    void commitSelection();
    void startProgress(qreal target);
    void animationFinished();
    void setLevel(int level);
    void switchToSelectedDesktop();
    int desktopWindowCount(VirtualDesktop *desktop) const;
    int populatedActivityCount() const;
    void rebuildLayout();
    void requestScratchpadState();
    void applyScratchpadState(const QString &raw);
    void chooseInitialSelection();
    void moveFocusBy(const QPointF &delta);
    void anchorPointer();
    void selectWindowAtPointer();
    QString windowAtPointer() const;
    void setSelected(const QString &id);
    void enterTabMode();
    void exitTabMode();
    void requestTabs(EffectWindow *window);
    void requestActivateTab(int index);
    void layoutTabs();
    void selectTabAtPointer();
    void toggleMonocleUnderCursor();
    void warpToWindow(EffectWindow *window);
    bool eligible(EffectWindow *window, bool anyActivity = false) const;
    QRectF rectFor(EffectWindow *window) const;
    VirtualDesktop *desktopFor(EffectWindow *window, const QList<VirtualDesktop *> &desktops) const;

    State m_state = State::Normal;
    bool m_sceneActive = false;
    bool m_gesture = false;
    bool m_open = false;
    bool m_monocleGesture = false;
    bool m_gestureBlocked = false;
    bool m_progressSettled = false;
    bool m_selectionMoved = false;
    bool m_commitOnClose = false;
    int m_levelFloor = 0;
    bool m_showDesktopNumbers = true;
    bool m_showWindowTitles = true;
    bool m_showMinimizedWindows = false;
    bool m_showScratchpadWindows = false;
    QSet<QString> m_scratchpadIds;
    bool m_sharedCenter = true;
    QRectF m_sharedCellRect;
    bool m_warpPointer = true;
    int m_padding = 0;
    int m_windowGap = 2;
    QString m_layoutStyle = QStringLiteral("clock");
    QString m_gestureMode = QStringLiteral("full");
    int m_level = 0;
    QPointF m_pointer;
    QPointF m_velocity;
    qreal m_minScale = 1.0;
    qreal m_progress = 0.0;
    QVariantMap m_layout;
    QVariantMap m_fromLayout;
    QVariantMap m_desktopCells;
    QVariantMap m_activityCells;
    QVariantList m_activityList;
    QVariantList m_activityDesktopList;
    KActivities::Consumer m_activityConsumer;
    QHash<QString, QRectF> m_rects;
    QString m_selectedId;
    bool m_tabMode = false;
    QVariantList m_tabs;
    QHash<QString, QVariantList> m_tabCache;
    QVector<QRectF> m_tabRects;
    int m_selectedTab = 0;
    QString m_tabWindowId;
    QString m_tabAppIcon;
    QProcess *m_tabProcess = nullptr;
    QProcess *m_tabActivateServer = nullptr;
    QString m_tabRequestWindowId;
    QTimer *m_tabActivateTimer = nullptr;
    QTimer *m_tabPrefetchTimer = nullptr;
    QVariantAnimation *m_animation = nullptr;
};

}
