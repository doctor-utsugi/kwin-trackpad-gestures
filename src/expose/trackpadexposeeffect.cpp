/*
    SPDX-FileCopyrightText: 2021 Vlad Zahorodnii <vlad.zahorodnii@kde.org>
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "trackpadexposeeffect.h"
#include "effect/effecthandler.h"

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

TrackpadExposeEffect::TrackpadExposeEffect()
    : m_shutdownTimer(new QTimer(this))
    , m_upAction(new QAction(this))
    , m_downAction(new QAction(this))
    , m_toggleAction(new QAction(this))
{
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
}

int TrackpadExposeEffect::animationDuration() const
{
    return m_animationDuration;
}

qreal TrackpadExposeEffect::maxSpeed() const
{
    return m_maxSpeed;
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

    const int duration = int(animationTime(150ms).count());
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
    // A capped speed can make the close animation outlast the timeout; closeFinished() ends it sooner.
    m_shutdownTimer->start(m_maxSpeed > 0 ? std::max(timeout, int(3000 / m_maxSpeed)) : timeout);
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
