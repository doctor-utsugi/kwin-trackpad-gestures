/*
    SPDX-FileCopyrightText: 2021 Vlad Zahorodnii <vlad.zahorodnii@kde.org>
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "trackpadexposeeffect.h"
#include "effect/effecthandler.h"
#include "input.h"
#include "input_event.h"
#include "input_event_spy.h"
#include "workspace.h"

#include <KConfigGroup>
#include <KGlobalAccel>
#include <KLocalizedString>

#include <QAction>
#include <QQmlEngine>
#include <QQuickItem>
#include <QTimer>

using namespace std::chrono_literals;

namespace KWin
{

// Observes input only, never changes or swallows it. KWin calls it before its gesture recognizer,
// so a prepared view is dropped before the other swipe effects see a fullscreen effect.
class FingerWatch : public InputEventSpy
{
public:
    explicit FingerWatch(TrackpadExposeEffect *effect)
        : m_effect(effect)
    {
    }

    void holdGestureBegin(PointerHoldGestureBeginEvent *event) override
    {
        if (event->fingerCount == m_effect->m_fingerCount) {
            m_effect->prewarm();
        }
    }
    void holdGestureEnd(PointerHoldGestureEndEvent *) override
    {
        holdFinished();
    }
    void holdGestureCancelled(PointerHoldGestureCancelEvent *) override
    {
        holdFinished();
    }
    void swipeGestureBegin(PointerSwipeGestureBeginEvent *event) override
    {
        m_effect->onSwipeBegin(event->fingerCount);
    }
    void swipeGestureUpdate(PointerSwipeGestureUpdateEvent *event) override
    {
        m_effect->onSwipeMove(event->delta);
    }
    void swipeGestureEnd(PointerSwipeGestureEndEvent *) override
    {
        m_effect->onSwipeFinish();
    }
    void swipeGestureCancelled(PointerSwipeGestureCancelEvent *) override
    {
        m_effect->onSwipeFinish();
    }
    void pointerButton(PointerButtonEvent *) override
    {
        m_effect->dropPrewarm();
    }
    void pointerAxis(PointerAxisEvent *) override
    {
        m_effect->dropPrewarm();
    }
    void keyboardKey(KeyboardKeyEvent *) override
    {
        m_effect->dropPrewarm();
    }
    void pinchGestureBegin(PointerPinchGestureBeginEvent *) override
    {
        m_effect->dropPrewarm();
    }

private:
    void holdFinished()
    {
        // Fingers that start moving end the hold just before the swipe begins; give it a moment.
        if (m_effect->m_prewarmed && !m_effect->m_watchingSwipe) {
            m_effect->m_prewarmTimer->start(100);
        }
    }

    TrackpadExposeEffect *m_effect;
};

TrackpadExposeEffect::TrackpadExposeEffect()
    : m_shutdownTimer(new QTimer(this))
    , m_upAction(new QAction(this))
    , m_downAction(new QAction(this))
    , m_toggleAction(new QAction(this))
    , m_prewarmTimer(new QTimer(this))
{
    m_prewarmTimer->setSingleShot(true);
    connect(m_prewarmTimer, &QTimer::timeout, this, &TrackpadExposeEffect::dropPrewarm);
    m_shutdownTimer->setSingleShot(true);
    connect(m_shutdownTimer, &QTimer::timeout, this, &TrackpadExposeEffect::realDeactivate);
    connect(effects, &EffectsHandler::screenAboutToLock, this, &TrackpadExposeEffect::realDeactivate);

    // The engine outlives the plugin and caches QML by URL, so drop the copy from a previous load.
    effects->qmlEngine()->trimComponentCache();
    setSource(QUrl(QStringLiteral("qrc:/trackpadexpose/Main.qml")));

    reconfigure(ReconfigureAll);

    // No default keys: they are set in System Settings > Shortcuts > KWin.
    m_toggleAction->setObjectName(QStringLiteral("TrackpadExpose"));
    m_toggleAction->setText(i18n("Toggle Trackpad Exposé"));
    KGlobalAccel::self()->setDefaultShortcut(m_toggleAction, {});
    KGlobalAccel::self()->setShortcut(m_toggleAction, {});
    connect(m_toggleAction, &QAction::triggered, this, &TrackpadExposeEffect::toggle);

    // Gestures can't be unregistered, so the finger count is read once per load.
    connect(m_upAction, &QAction::triggered, this, &TrackpadExposeEffect::onUpReleased);
    connect(m_downAction, &QAction::triggered, this, &TrackpadExposeEffect::onDownReleased);
    effects->registerTouchpadSwipeShortcut(SwipeDirection::Up, m_fingerCount, m_upAction, [this](qreal progress) {
        onUpProgress(progress);
    });
    effects->registerTouchpadSwipeShortcut(SwipeDirection::Down, m_fingerCount, m_downAction, [this](qreal progress) {
        onDownProgress(progress);
    });

    m_fingerWatch = std::make_unique<FingerWatch>(this);
    input()->installInputEventSpy(m_fingerWatch.get());
}

TrackpadExposeEffect::~TrackpadExposeEffect()
{
    input()->uninstallInputEventSpy(m_fingerWatch.get());
}

int TrackpadExposeEffect::animationDuration() const
{
    return m_animationDuration;
}

qreal TrackpadExposeEffect::maxSpeed() const
{
    return m_maxSpeed;
}

qreal TrackpadExposeEffect::releaseSpeed() const
{
    return m_releaseSpeed;
}

bool TrackpadExposeEffect::isPrewarming() const
{
    return m_prewarmed && m_status == Status::Inactive;
}

bool TrackpadExposeEffect::ignoreMinimized() const
{
    return false;
}

int TrackpadExposeEffect::requestedEffectChainPosition() const
{
    return 70;
}

void TrackpadExposeEffect::reconfigure(ReconfigureFlags)
{
    const KConfigGroup group = effects->config()->group(QStringLiteral("Effect-trackpadexpose"));
    m_fingerCount = group.readEntry("FingerCount", 3);
    m_distanceThreshold = group.readEntry("DistanceThreshold", 0.3);
    m_flickVelocity = group.readEntry("FlickVelocity", 1.5);

    const qreal maxSpeed = std::max(0.0, group.readEntry("MaxSpeed", 6.0));
    if (m_maxSpeed != maxSpeed) {
        m_maxSpeed = maxSpeed;
        Q_EMIT maxSpeedChanged();
    }
    const qreal releaseSpeed = std::max(0.0, group.readEntry("ReleaseSpeed", 12.0));
    if (m_releaseSpeed != releaseSpeed) {
        m_releaseSpeed = releaseSpeed;
        Q_EMIT releaseSpeedChanged();
    }

    // Long enough that the ease-out at the end can be seen.
    const int duration = int(animationTime(350ms).count());
    if (m_animationDuration != duration) {
        m_animationDuration = duration;
        Q_EMIT animationDurationChanged();
    }
}

qreal TrackpadExposeEffect::partialActivationFactor() const
{
    return m_partialActivationFactor;
}

void TrackpadExposeEffect::setPartialActivationFactor(qreal factor)
{
    if (m_partialActivationFactor != factor) {
        m_partialActivationFactor = factor;
        Q_EMIT partialActivationFactorChanged();
    }
}

bool TrackpadExposeEffect::gestureInProgress() const
{
    return m_gestureInProgress;
}

void TrackpadExposeEffect::setGestureInProgress(bool gesture)
{
    if (m_gestureInProgress != gesture) {
        m_gestureInProgress = gesture;
        Q_EMIT gestureInProgressChanged();
    }
}

bool TrackpadExposeEffect::shouldComplete() const
{
    return m_swipe.shouldComplete(m_distanceThreshold, m_flickVelocity);
}

void TrackpadExposeEffect::onUpProgress(qreal progress)
{
    if (effects->hasActiveFullScreenEffect() && effects->activeFullScreenEffect() != this) {
        return;
    }
    if (m_status == Status::Inactive || m_status == Status::Activating) {
        m_swipe.record(progress);
        partialActivate(progress);
        if (progress >= 1 && m_endDistance <= 0 && m_swipeDelta.y() < 0) {
            m_endDistance = -m_swipeDelta.y();
        }
    }
}

void TrackpadExposeEffect::onDownProgress(qreal progress)
{
    if (effects->hasActiveFullScreenEffect() && effects->activeFullScreenEffect() != this) {
        return;
    }
    m_swipe.record(progress);
    if (m_status == Status::Active || m_status == Status::Deactivating) {
        partialDeactivate(progress);
    }
}

void TrackpadExposeEffect::onUpReleased()
{
    if (m_status == Status::Activating) {
        if (shouldComplete()) {
            activate();
        } else {
            deactivate(m_animationDuration);
        }
    }
    m_swipe.reset();
}

void TrackpadExposeEffect::onDownReleased()
{
    if (m_status == Status::Deactivating) {
        if (shouldComplete()) {
            deactivate(m_animationDuration);
        } else {
            activate();
        }
    }
    m_swipe.reset();
}

void TrackpadExposeEffect::activate()
{
    if (effects->isScreenLocked()) {
        return;
    }

    // Reopened while the close animation runs: the views still exist and need restarting.
    if (m_shutdownTimer->isActive()) {
        m_shutdownTimer->stop();
        const auto screens = effects->screens();
        for (const auto screen : screens) {
            if (QuickSceneView *view = viewForScreen(screen)) {
                QMetaObject::invokeMethod(view->rootItem(), "start");
            }
        }
    }
    m_status = Status::Active;

    setGestureInProgress(false);
    setPartialActivationFactor(1);

    m_searchText = QString();
    setRunning(true);
}

void TrackpadExposeEffect::toggle()
{
    if (effects->hasActiveFullScreenEffect() && effects->activeFullScreenEffect() != this) {
        return;
    }
    if (m_status == Status::Active || m_status == Status::Activating) {
        deactivate(m_animationDuration);
    } else {
        activate();
    }
}

void TrackpadExposeEffect::partialActivate(qreal factor)
{
    if (effects->isScreenLocked()) {
        return;
    }

    if (m_prewarmed) {
        m_prewarmed = false;
        m_prewarmTimer->stop();
    }

    // A new swipe can start while the previous close animation is still running.
    if (m_shutdownTimer->isActive()) {
        m_shutdownTimer->stop();
        const auto screens = effects->screens();
        for (const auto screen : screens) {
            if (QuickSceneView *view = viewForScreen(screen)) {
                QMetaObject::invokeMethod(view->rootItem(), "start");
            }
        }
    }

    m_status = Status::Activating;

    setPartialActivationFactor(factor);
    setGestureInProgress(true);

    m_searchText = QString();
    setRunning(true);
}

void TrackpadExposeEffect::prewarm()
{
    // Any fullscreen effect makes KWin leave show desktop, so a view built then would bring the
    // windows back under resting fingers.
    if (m_prewarmed || isRunning() || m_status != Status::Inactive || effects->isScreenLocked()
        || effects->hasActiveFullScreenEffect() || workspace()->showingDesktop()) {
        return;
    }
    // At factor 0 the view looks like the desktop itself, so building it early shows nothing.
    setPartialActivationFactor(0);
    setGestureInProgress(true);
    m_searchText = QString();
    setRunning(true);
    if (!isRunning()) {
        setGestureInProgress(false);
        return;
    }
    m_prewarmed = true;
    // Fingers resting for a long time without a swipe.
    m_prewarmTimer->start(3000);
}

void TrackpadExposeEffect::dropPrewarm()
{
    if (!m_prewarmed) {
        return;
    }
    m_prewarmed = false;
    m_prewarmTimer->stop();
    if (m_status != Status::Inactive) {
        return;
    }
    setRunning(false);
    setGestureInProgress(false);
}

void TrackpadExposeEffect::onSwipeBegin(int fingerCount)
{
    m_prewarmTimer->stop();
    m_watchingSwipe = fingerCount == m_fingerCount;
    m_swipeDelta = QPointF();
    m_swipeAxisLocked = false;
    m_endDistance = 0;
    setOvershoot(0);
    if (!m_watchingSwipe) {
        dropPrewarm();
    }
}

void TrackpadExposeEffect::onSwipeMove(const QPointF &delta)
{
    if (!m_watchingSwipe) {
        return;
    }
    // The same direction rule as KWin's gesture recognizer, which runs right after this.
    m_swipeDelta += delta;
    if (!m_swipeAxisLocked) {
        m_swipeVertical = std::abs(m_swipeDelta.y()) > std::abs(m_swipeDelta.x());
        m_swipeAxisLocked = std::abs(m_swipeDelta.x()) >= 5 || std::abs(m_swipeDelta.y()) >= 5;
    }
    if (m_prewarmed && (!m_swipeVertical || m_swipeDelta.y() >= 0)) {
        dropPrewarm();
    }
    // KWin stops the progress at 1; past that, how much further the fingers went, for a rubber band.
    if (m_endDistance > 0 && m_status == Status::Activating) {
        setOvershoot(std::max(0.0, -m_swipeDelta.y() - m_endDistance) / m_endDistance);
    }
}

qreal TrackpadExposeEffect::overshoot() const
{
    return m_overshoot;
}

void TrackpadExposeEffect::setOvershoot(qreal overshoot)
{
    if (m_overshoot != overshoot) {
        m_overshoot = overshoot;
        Q_EMIT overshootChanged();
    }
}

void TrackpadExposeEffect::onSwipeFinish()
{
    m_watchingSwipe = false;
    m_endDistance = 0;
    setOvershoot(0);
    // A swipe up that took the view over has already cleared m_prewarmed.
    dropPrewarm();
}

void TrackpadExposeEffect::partialDeactivate(qreal factor)
{
    m_status = Status::Deactivating;

    setPartialActivationFactor(1.0 - factor);
    setGestureInProgress(true);
}

void TrackpadExposeEffect::deactivate(int timeout)
{
    const auto screens = effects->screens();
    for (const auto screen : screens) {
        if (QuickSceneView *view = viewForScreen(screen)) {
            QMetaObject::invokeMethod(view->rootItem(), "stop");
        }
    }
    // The view ends the close through closeFinished(); the timer is only a fallback.
    m_shutdownTimer->start(std::max(timeout, 1000));
    // While closing, an upward swipe reopens the view instead of waiting for the timer.
    m_status = Status::Inactive;

    setGestureInProgress(false);
    setPartialActivationFactor(0.0);
}

void TrackpadExposeEffect::closeFinished()
{
    // Called from a QML signal handler: tearing the view down there would delete it mid-handler.
    QTimer::singleShot(0, this, [this]() {
        if (m_status == Status::Inactive && m_shutdownTimer->isActive()) {
            m_shutdownTimer->stop();
            realDeactivate();
        }
    });
}

void TrackpadExposeEffect::realDeactivate()
{
    setRunning(false);
    m_status = Status::Inactive;
}

} // namespace KWin

#include "moc_trackpadexposeeffect.cpp"
