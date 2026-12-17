/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "trackpadshowdesktopeffect.h"
#include "core/output.h"
#include "effect/effecthandler.h"
#include "prewarm.h"
#include "input.h"
#include "input_event.h"
#include "input_event_spy.h"

#include <KConfigGroup>

#include <QVariantAnimation>

#include <cmath>

using namespace std::chrono_literals;

namespace KWin
{

// Finger travel, in touchpad units, before a swipe commits to an axis.
static constexpr qreal s_axisLockDistance = 12;
// How quickly the windows catch up with the fingers, in seconds.
static constexpr qreal s_followTime = 0.035;

// KWin's swipe shortcuts stop reporting progress after a short travel, and the
// Exposé effect already claims the downward swipe, so this follows the raw deltas.
class ShowDesktopSwipeSpy : public InputEventSpy
{
public:
    explicit ShowDesktopSwipeSpy(TrackpadShowDesktopEffect *effect)
        : m_effect(effect)
    {
    }

    void swipeGestureBegin(PointerSwipeGestureBeginEvent *event) override
    {
        m_effect->swipeBegin(event->fingerCount);
    }
    void swipeGestureUpdate(PointerSwipeGestureUpdateEvent *event) override
    {
        m_effect->swipeUpdate(event->delta);
    }
    void swipeGestureEnd(PointerSwipeGestureEndEvent *) override
    {
        m_effect->swipeEnd();
    }
    void swipeGestureCancelled(PointerSwipeGestureCancelEvent *) override
    {
        m_effect->swipeEnd();
    }

private:
    TrackpadShowDesktopEffect *m_effect;
};

TrackpadShowDesktopEffect::TrackpadShowDesktopEffect()
    : m_spy(std::make_unique<ShowDesktopSwipeSpy>(this))
    , m_animation(new QVariantAnimation(this))
{
    m_animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        setProgress(value.toReal());
    });
    connect(m_animation, &QVariantAnimation::finished, this, &TrackpadShowDesktopEffect::finish);

    connect(effects, &EffectsHandler::showingDesktopChanged, this, &TrackpadShowDesktopEffect::onShowingDesktopChanged);
    connect(effects, &EffectsHandler::windowDeleted, this, [this](EffectWindow *w) {
        m_windows.erase(w);
    });
    connect(effects, &EffectsHandler::screenAboutToLock, this, &TrackpadShowDesktopEffect::finish);

    reconfigure(ReconfigureAll);
    input()->installInputEventSpy(m_spy.get());
}

TrackpadShowDesktopEffect::~TrackpadShowDesktopEffect()
{
    if (input()) {
        input()->uninstallInputEventSpy(m_spy.get());
    }
}

bool TrackpadShowDesktopEffect::supported()
{
    return effects->animationsSupported();
}

void TrackpadShowDesktopEffect::reconfigure(ReconfigureFlags)
{
    const KConfigGroup group = effects->config()->group(QStringLiteral("Effect-trackpadshowdesktop"));
    m_fingerCount = group.readEntry("FingerCount", 3);
    m_swipeDistance = std::max(50.0, group.readEntry("SwipeDistance", 200.0));
    m_distanceThreshold = group.readEntry("DistanceThreshold", 0.3);
    m_flickVelocity = group.readEntry("FlickVelocity", 1.0);
    m_maxSpeed = std::max(0.0, group.readEntry("MaxSpeed", 6.0));
    m_releaseSpeed = std::max(0.0, group.readEntry("ReleaseSpeed", 12.0));
    m_animationDuration = TPX_MS(animationTime(150ms));
}

int TrackpadShowDesktopEffect::requestedEffectChainPosition() const
{
    return 60;
}

bool TrackpadShowDesktopEffect::isActive() const
{
    return m_state != State::Idle;
}

bool TrackpadShowDesktopEffect::affected(EffectWindow *w) const
{
    return w->isManaged() && !w->isDeleted() && !w->isDesktop() && !w->isDock() && !w->isOnScreenDisplay()
        && !w->isNotification() && !w->isCriticalNotification() && !w->isMinimized() && w->isOnCurrentDesktop()
        && w->isOnCurrentActivity();
}

void TrackpadShowDesktopEffect::collectWindows(bool hiding)
{
    m_windows.clear();
    const auto windows = effects->stackingOrder();
    for (EffectWindow *w : windows) {
        const bool take = hiding ? (affected(w) && !w->isHiddenByShowDesktop()) : w->isHiddenByShowDesktop();
        if (!take) {
            continue;
        }
        // Towards the nearest corner of its screen, until just out of it.
        const QRectF geometry = w->frameGeometry();
        const QRectF screen = w->screen() ? QRectF(w->screen()->geometry()) : geometry;
        const qreal dx = geometry.center().x() < screen.center().x() ? screen.left() - geometry.right() : screen.right() - geometry.left();
        const qreal dy = geometry.center().y() < screen.center().y() ? screen.top() - geometry.bottom() : screen.bottom() - geometry.top();
        // Hidden windows are not painted; this keeps them painted while they move.
        m_windows.emplace(w, Moved{QPointF(dx, dy), EffectWindowVisibleRef(w, EffectWindow::PAINT_DISABLED)});
    }
}

void TrackpadShowDesktopEffect::swipeBegin(int fingerCount)
{
    m_rawActive = fingerCount == m_fingerCount;
    m_rawAxis = 0;
    m_rawDelta = QPointF();
}

void TrackpadShowDesktopEffect::swipeUpdate(const QPointF &delta)
{
    if (!m_rawActive) {
        return;
    }
    m_rawDelta += delta;

    if (m_rawAxis == 0) {
        if (std::abs(m_rawDelta.x()) + std::abs(m_rawDelta.y()) < s_axisLockDistance) {
            return;
        }
        // Only a swipe that starts downwards is ours; up and sideways belong to other effects.
        m_rawAxis = (m_rawDelta.y() > std::abs(m_rawDelta.x())) ? 1 : -1;
        if (m_rawAxis == 1) {
            if (m_state == State::Animating || effects->isScreenLocked() || otherEffectHoldsScreen()) {
                m_rawAxis = -1;
                return;
            }
            const auto windows = effects->stackingOrder();
            m_hiding = std::none_of(windows.begin(), windows.end(), [](EffectWindow *w) {
                return w->isHiddenByShowDesktop();
            });
            collectWindows(m_hiding);
            m_swipe.reset();
            m_progress = 0;
            m_gestureTarget = 0;
            m_frameClock.restart();
            m_state = State::Gesture;
        }
    }
    if (m_rawAxis != 1 || m_state != State::Gesture) {
        return;
    }

    const qreal progress = std::clamp(m_rawDelta.y() / m_swipeDistance, 0.0, 1.0);
    m_swipe.record(progress);
    m_gestureTarget = progress;
    effects->addRepaintFull();
}

void TrackpadShowDesktopEffect::swipeEnd()
{
    const bool ours = m_rawActive && m_rawAxis == 1 && m_state == State::Gesture;
    m_rawActive = false;
    m_rawAxis = 0;
    if (!ours) {
        return;
    }
    if (m_swipe.shouldComplete(m_distanceThreshold, m_flickVelocity)) {
        animateTo(1, true, true);
    } else {
        animateTo(0, false, true);
    }
    m_swipe.reset();
}

void TrackpadShowDesktopEffect::onShowingDesktopChanged(bool showing)
{
    if (m_changing || m_state != State::Idle) {
        return;
    }
    // Toggled some other way: play the same movement on its own.
    m_hiding = showing;
    if (showing) {
        collectWindows(false);
    } else {
        // The windows are back already; take those that showing the desktop would hide.
        collectWindows(true);
    }
    if (m_windows.empty()) {
        return;
    }
    m_progress = 0;
    m_state = State::Gesture;
    animateTo(1, false, false);
}

void TrackpadShowDesktopEffect::setProgress(qreal progress)
{
    m_progress = progress;
    effects->addRepaintFull();
}

void TrackpadShowDesktopEffect::animateTo(qreal target, bool commit, bool capped)
{
    if (commit) {
        // Switch now, so the state is right even if the animation is cut short;
        // the windows stay painted until it ends.
        m_changing = true;
        effects->setShowingDesktop(m_hiding);
        m_changing = false;
    }
    m_state = State::Animating;
    m_animation->stop();
    m_animation->setStartValue(m_progress);
    m_animation->setEndValue(target);
    const qreal distance = std::abs(target - m_progress);
    int duration = std::max(50, int(m_animationDuration * distance));
    if (capped && m_releaseSpeed > 0) {
        // OutCubic starts at three times its average speed; stretch it so that peak stays under m_releaseSpeed.
        duration = std::max(duration, int(3000 * distance / m_releaseSpeed));
    }
    m_animation->setDuration(duration);
    m_animation->start();
}

void TrackpadShowDesktopEffect::finish()
{
    m_animation->stop();
    m_windows.clear();
    m_state = State::Idle;
    m_progress = 0;
    effects->addRepaintFull();
}

void TrackpadShowDesktopEffect::prePaintScreen(ScreenPrePaintData &data TPX_PRESENT_TIME_PARAM)
{
    if (m_state != State::Idle) {
        data.mask |= PAINT_SCREEN_WITH_TRANSFORMED_WINDOWS;
    }
    if (m_state == State::Gesture && m_rawAxis == 1) {
        const qreal dt = std::clamp(m_frameClock.restart() / 1000.0, 0.0, 0.05);
        const qreal diff = m_gestureTarget - m_progress;
        if (m_maxSpeed > 0) {
            m_progress += std::clamp(diff * (1 - std::exp(-dt / s_followTime)), -m_maxSpeed * dt, m_maxSpeed * dt);
        } else {
            m_progress = m_gestureTarget;
        }
        if (std::abs(m_gestureTarget - m_progress) > 0.001) {
            effects->addRepaintFull();
        } else {
            m_progress = m_gestureTarget;
        }
    }
    effects->prePaintScreen(data TPX_PRESENT_TIME_ARG);
}

void TrackpadShowDesktopEffect::prePaintWindow(RenderView *view, EffectWindow *w, WindowPrePaintData &data TPX_PRESENT_TIME_PARAM)
{
    if (m_windows.contains(w)) {
        data.setTransformed();
    }
    effects->prePaintWindow(view, w, data TPX_PRESENT_TIME_ARG);
}

TPX_PAINT_RESULT TrackpadShowDesktopEffect::paintWindow(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, int mask, const Region &deviceRegion, WindowPaintData &data)
{
    const auto it = m_windows.find(w);
    if (it != m_windows.end()) {
        const qreal away = m_hiding ? m_progress : 1 - m_progress;
        data.translate(it->second.offset.x() * away, it->second.offset.y() * away);
    }
    TPX_PAINT(effects->paintWindow(renderTarget, viewport, w, mask, deviceRegion, data));
}

} // namespace KWin

#include "moc_trackpadshowdesktopeffect.cpp"
