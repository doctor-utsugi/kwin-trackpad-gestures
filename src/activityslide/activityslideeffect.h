/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "effect/effect.h"
#include "kwincompat.h"
#include "effect/effectwindow.h"
#include "swipetracker.h"

#include <QPointF>
#include <QPointer>
#include <QList>
#include <QStringList>

#include <functional>
#include <map>
#include <memory>
#include <optional>

#include <QColor>
#include <QRectF>

class QAction;
class QTimer;
class QVariantAnimation;

namespace KWin
{

class GLFramebuffer;
class GLTexture;
class LogicalOutput;
class SwipeSpy;

// Where the slide is, on the session bus at org.kde.KWin /ActivitySlide, so a panel
// widget can move its own indicator along with the fingers. While active, the
// screen shows `from` moved `progress` of the way towards `to`; `to` is empty when
// there is no activity on that side and the desktop only gives a little. `gesture`
// tells a slide driven by the fingers from one started by a click or a shortcut.
// A panel widget can also hand over the geometry of its highlight bar with
// SetIndicator; the effect then draws that bar itself, so it keeps up with the
// fingers, and sets `drawsIndicator` to tell the widget to leave its own off.
class SlideState : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.doctorutsugi.ActivitySlide")
    Q_PROPERTY(bool active MEMBER active)
    Q_PROPERTY(QString from MEMBER from)
    Q_PROPERTY(QString to MEMBER to)
    Q_PROPERTY(int direction MEMBER direction)
    Q_PROPERTY(double progress MEMBER progress)
    Q_PROPERTY(bool gesture MEMBER gesture)
    Q_PROPERTY(bool drawsIndicator MEMBER drawsIndicator)

public:
    using QObject::QObject;

    // Sends PropertiesChanged when something differs from what was last sent.
    void publish(bool active, const QString &from, const QString &to, int direction, double progress, bool gesture);

    bool active = false;
    QString from;
    QString to;
    int direction = 1;
    double progress = 0;
    bool gesture = false;
    bool drawsIndicator = false;

public Q_SLOTS:
    // JSON: {"window": [w, h], "tabs": {"<activity id>": [x, y, w, h], ...},
    // "thickness": px, "color": "#rrggbb", "onTop": bool}, in the panel window's coordinates.
    Q_SCRIPTABLE void SetIndicator(const QString &json);

Q_SIGNALS:
    void indicatorChanged(const QString &json);
};

// Slides between KDE activities. The windows of both activities are painted live:
// the effect holds those of the inactive one visible while it slides. Plasma only
// shows the current activity's desktop (wallpaper and desktop widgets), so the
// other one is a picture of that desktop, taken when it was last shown or right
// after login. After a switch the picture stays over the live desktop until Plasma
// has finished redrawing it, then fades into it.
// A horizontal three-finger swipe drives the slide; switches made elsewhere
// (the activity pager, Meta+Tab) play it on their own. A four-finger swipe also
// takes the focused window along: it stays put while the activities slide under it.
class ActivitySlideEffect : public Effect
{
    Q_OBJECT

public:
    ActivitySlideEffect();
    ~ActivitySlideEffect() override;

    static bool supported();

    void reconfigure(ReconfigureFlags) override;
    int requestedEffectChainPosition() const override;
    bool isActive() const override;

    void prePaintScreen(ScreenPrePaintData &data TPX_PRESENT_TIME_PARAM) override;
    TPX_PAINT_RESULT paintScreen(const RenderTarget &renderTarget, const RenderViewport &viewport, int mask, const Region &deviceRegion, LogicalOutput *screen) override;
    void prePaintWindow(RenderView *view, EffectWindow *w, WindowPrePaintData &data TPX_PRESENT_TIME_PARAM) override;
    TPX_PAINT_RESULT paintWindow(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, int mask, const Region &deviceRegion, WindowPaintData &data) override;

    // Raw touchpad swipe events, fed by SwipeSpy.
    void swipeBegin(int fingerCount);
    void swipeUpdate(const QPointF &delta);
    void swipeEnd();

private:
    enum class State {
        Idle,
        // Fingers on the touchpad.
        Gesture,
        Animating,
        // Something else is switching activities; the target isn't known yet.
        ExternalPending,
        // The slide is over; the picture of the new desktop fades into the live one.
        Settling,
        // Visiting every activity behind a still image to take a picture of its desktop.
        Preloading,
    };

    enum class Axis {
        Undecided,
        Horizontal,
        Other,
    };

    enum class Side {
        Neither,
        From,
        To,
        Both,
    };

    enum class Capture {
        None,
        Desktop,
        Everything,
    };

    struct Snapshot {
        std::unique_ptr<GLTexture> texture;
        std::unique_ptr<GLFramebuffer> framebuffer;
    };
    using Snapshots = std::map<LogicalOutput *, std::shared_ptr<Snapshot>>;

    void refreshActivities();

    void onSwipeProgress(int fingerDirection, qreal progress);
    void onSwipeReleased();
    void onActivityAboutToChange();
    void onActivityChanged(const QString &id);

    Snapshots capture(Capture what);
    void captureDesktop(const QString &activity);
    void requestSwitch(const QString &id);
    void holdWindowsVisible();
    void animateTo(qreal target, std::function<void()> finished);
    // Calls done once the desktop has been quiet for a moment after repainting, or after limit.
    void waitForQuietDesktop(std::chrono::milliseconds limit, std::function<void()> done);
    void desktopQuiet();
    void settle();
    void finish();
    void setProgress(qreal progress);
    void publishState();

    void schedulePreload();
    void startPreload();
    void preloadNext();

    // Moves the carried window to the activity being switched to, or back if the switch didn't happen.
    void dropCarried();
    bool slides(EffectWindow *w) const;
    Side sideOf(EffectWindow *w) const;
    // Horizontal offset, in logical pixels, of that side's activity on this screen.
    qreal offsetOf(Side side, LogicalOutput *screen) const;
    void paintDesktop(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, int mask, const Region &deviceRegion, WindowPaintData &data);
    void setIndicator(const QString &json);
    bool drawsIndicatorOn(EffectWindow *w) const;
    void updateDrawsIndicator();
    // The bar's rectangle, in the panel window's coordinates.
    QRectF indicatorRect() const;
    void drawIndicator(const RenderViewport &viewport, EffectWindow *panel);
    void drawImage(const Snapshots &images, const RenderViewport &viewport, LogicalOutput *screen, qreal offset, qreal opacity);

    std::unique_ptr<SwipeSpy> m_spy;
    SlideState *m_slideState;
    QAction *m_leftAction;
    QAction *m_rightAction;
    QAction *m_carryLeftAction;
    QAction *m_carryRightAction;
    QVariantAnimation *m_animation;
    std::function<void()> m_animationFinished;
    QVariantAnimation *m_fadeAnimation;
    QTimer *m_switchTimeout;
    // Restarted by every repaint of the desktop.
    QTimer *m_quietTimer;
    QTimer *m_quietLimit;
    std::function<void()> m_quietDone;
    QList<QMetaObject::Connection> m_damageConnections;
    QTimer *m_preloadTimer;
    SwipeTracker m_swipe;

    bool m_rawActive = false;
    bool m_rawCarry = false;
    Axis m_rawAxis = Axis::Undecided;
    QPointF m_rawDelta;
    int m_rawDirection = 0;

    // Picture of each activity's desktop, without windows or panels.
    std::map<QString, Snapshots> m_desktopLook;
    // Windows of the two activities, held visible while the slide runs.
    std::map<EffectWindow *, EffectWindowVisibleRef> m_visibleRefs;
    // Window taken along by a four-finger swipe; it doesn't slide and is painted on top.
    QPointer<EffectWindow> m_carried;
    // The live desktop may still be redrawing after the switch; its picture stands in for it.
    bool m_holdDesktop = false;
    Capture m_capturing = Capture::None;
    LogicalOutput *m_paintingScreen = nullptr;

    // Still image of the screen shown while preloading.
    Snapshots m_freeze;
    QStringList m_preloadQueue;
    QString m_preloadTarget;
    QString m_preloadHome;
    bool m_preloaded = false;

    QStringList m_activities;
    QString m_currentActivity;
    QString m_fromActivity;
    QString m_toActivity;
    // Activity we asked the activity manager to switch to and haven't seen yet.
    QString m_pendingSwitch;
    int m_direction = 1;
    qreal m_progress = 0;
    // Whether the fingers started this slide.
    bool m_byGesture = false;
    // The fingers let go past the threshold: the slide runs on to the end while
    // the activity manager switches, whichever finishes first.
    bool m_committed = false;
    bool m_slideDone = false;

    struct Indicator {
        QSizeF window;
        std::map<QString, QRectF> tabs;
        qreal thickness = 2;
        QColor color;
        bool onTop = false;
    };
    std::optional<Indicator> m_indicator;
    qreal m_fade = 0;
    State m_state = State::Idle;

    int m_fingerCount = 3;
    int m_carryFingerCount = 4;
    qreal m_swipeDistance = 400;
    qreal m_distanceThreshold = 0.5;
    qreal m_flickVelocity = 1.5;
    bool m_naturalSwipe = true;
    bool m_preloadDesktops = true;
    int m_animationDuration = 300;
};

} // namespace KWin
