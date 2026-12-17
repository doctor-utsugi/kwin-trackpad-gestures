/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "effect/effect.h"
#include "kwincompat.h"
#include "effect/effectwindow.h"
#include "swipetracker.h"

#include <QElapsedTimer>
#include <QPointF>

#include <map>
#include <memory>

class QVariantAnimation;

namespace KWin
{

class ShowDesktopSwipeSpy;

// Show desktop driven by a three-finger swipe down. The windows move towards the
// nearest screen corner as far as the fingers have gone; past half the way, or on
// a flick, the desktop is shown, otherwise they come back. The same swipe while
// the desktop is shown brings them back the same way. Show desktop toggled any
// other way (Meta+D, the panel button) plays the same movement.
class TrackpadShowDesktopEffect : public Effect
{
    Q_OBJECT

public:
    TrackpadShowDesktopEffect();
    ~TrackpadShowDesktopEffect() override;

    static bool supported();

    void reconfigure(ReconfigureFlags) override;
    int requestedEffectChainPosition() const override;
    bool isActive() const override;

    void prePaintScreen(ScreenPrePaintData &data TPX_PRESENT_TIME_PARAM) override;
    void prePaintWindow(RenderView *view, EffectWindow *w, WindowPrePaintData &data TPX_PRESENT_TIME_PARAM) override;
    TPX_PAINT_RESULT paintWindow(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, int mask, const Region &deviceRegion, WindowPaintData &data) override;

    // Raw touchpad swipe events, fed by ShowDesktopSwipeSpy.
    void swipeBegin(int fingerCount);
    void swipeUpdate(const QPointF &delta);
    void swipeEnd();

private:
    enum class State {
        Idle,
        Gesture,
        Animating,
    };

    struct Moved {
        // Where the window goes when fully out of the way.
        QPointF offset;
        EffectWindowVisibleRef visible;
    };

    // Windows that showing the desktop hides, or hid if it is shown already.
    bool affected(EffectWindow *w) const;
    void collectWindows(bool hiding);
    void onShowingDesktopChanged(bool showing);
    void setProgress(qreal progress);
    // capped: the speed limit only applies after a swipe; Meta+D or the panel button stays fast.
    void animateTo(qreal target, bool commit, bool capped);
    void finish();

    std::unique_ptr<ShowDesktopSwipeSpy> m_spy;
    QVariantAnimation *m_animation;
    SwipeTracker m_swipe;
    std::map<EffectWindow *, Moved> m_windows;

    State m_state = State::Idle;
    // Whether the windows are going away (showing the desktop) or coming back.
    bool m_hiding = true;
    // How far along that movement, 0 to 1.
    qreal m_progress = 0;
    // Where the fingers are; m_progress chases it each frame at a capped speed.
    qreal m_gestureTarget = 0;
    QElapsedTimer m_frameClock;
    // Set while this effect changes show desktop itself, so it doesn't animate twice.
    bool m_changing = false;

    bool m_rawActive = false;
    int m_rawAxis = 0;
    QPointF m_rawDelta;

    int m_fingerCount = 3;
    qreal m_swipeDistance = 300;
    qreal m_distanceThreshold = 0.5;
    qreal m_flickVelocity = 1.5;
    int m_animationDuration = 150;
    // Top speed the windows chase the fingers at, in full movements per second; 0 follows them raw.
    qreal m_maxSpeed = 6;
    // Top speed of the animation after the fingers lift; 0 lets it run at the normal duration.
    qreal m_releaseSpeed = 12;
};

} // namespace KWin
