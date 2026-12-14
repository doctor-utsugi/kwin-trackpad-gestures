/*
    SPDX-FileCopyrightText: 2021 Vlad Zahorodnii <vlad.zahorodnii@kde.org>
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "effect/quickeffect.h"
#include "swipetracker.h"

#include <QList>
#include <QPointF>
#include <QUuid>

#include <memory>

class QAction;

namespace KWin
{

class FingerWatch;

// Present Windows for the current desktop, opened and closed by a three-finger
// touchpad swipe whose progress drives the layout animation in real time.
class TrackpadExposeEffect : public QuickSceneEffect
{
    Q_OBJECT
    Q_PROPERTY(int animationDuration READ animationDuration NOTIFY animationDurationChanged)
    Q_PROPERTY(qreal maxSpeed READ maxSpeed NOTIFY maxSpeedChanged)
    Q_PROPERTY(qreal releaseSpeed READ releaseSpeed NOTIFY releaseSpeedChanged)
    Q_PROPERTY(bool ignoreMinimized READ ignoreMinimized CONSTANT)
    // Read by the other swipe effects through prewarm.h.
    Q_PROPERTY(bool prewarming READ isPrewarming)
    Q_PROPERTY(qreal partialActivationFactor READ partialActivationFactor NOTIFY partialActivationFactorChanged)
    Q_PROPERTY(bool gestureInProgress READ gestureInProgress NOTIFY gestureInProgressChanged)
    // How far past the end the fingers went, in units of the full swipe.
    Q_PROPERTY(qreal overshoot READ overshoot NOTIFY overshootChanged)
    Q_PROPERTY(QString searchText MEMBER m_searchText NOTIFY searchTextChanged)
    Q_PROPERTY(QList<QUuid> selectedIds MEMBER m_windowIds NOTIFY selectedIdsChanged)

public:
    enum class Status {
        Inactive,
        Activating,
        Deactivating,
        Active
    };

    TrackpadExposeEffect();
    ~TrackpadExposeEffect() override;

    int animationDuration() const;
    qreal maxSpeed() const;
    qreal releaseSpeed() const;
    bool ignoreMinimized() const;
    bool isPrewarming() const;
    qreal overshoot() const;
    void setOvershoot(qreal overshoot);

    void reconfigure(ReconfigureFlags) override;
    int requestedEffectChainPosition() const override;

    qreal partialActivationFactor() const;
    bool gestureInProgress() const;

public Q_SLOTS:
    void activate();
    void deactivate(int timeout);
    // Opens or closes the view from the keyboard shortcut.
    void toggle();
    // The close animation ended; shuts the effect down without waiting for the timer.
    void closeFinished();

Q_SIGNALS:
    void animationDurationChanged();
    void maxSpeedChanged();
    void releaseSpeedChanged();
    void partialActivationFactorChanged();
    void gestureInProgressChanged();
    void overshootChanged();
    void searchTextChanged();
    void selectedIdsChanged();

private:
    friend class FingerWatch;

    void onUpProgress(qreal progress);
    void onDownProgress(qreal progress);
    void onUpReleased();
    void onDownReleased();

    void partialActivate(qreal factor);
    void partialDeactivate(qreal factor);
    void realDeactivate();

    // Building the view stalls KWin for about 100 ms, so it starts while three fingers rest on
    // the touchpad, before they move. A swipe up takes it over; anything else drops it.
    void prewarm();
    void dropPrewarm();
    void onSwipeBegin(int fingerCount);
    void onSwipeMove(const QPointF &delta);
    void onSwipeFinish();

    void setPartialActivationFactor(qreal factor);
    void setGestureInProgress(bool gesture);

    bool shouldComplete() const;

    QTimer *m_shutdownTimer;
    QAction *m_upAction;
    QAction *m_downAction;
    QAction *m_toggleAction;
    QList<QUuid> m_windowIds;
    QString m_searchText;
    Status m_status = Status::Inactive;
    qreal m_partialActivationFactor = 0;
    bool m_gestureInProgress = false;
    int m_animationDuration = 150;
    // Top speed the view chases the fingers at, in full movements per second; 0 follows them raw.
    qreal m_maxSpeed = 6;
    // Top speed of the animation after the fingers lift; 0 lets it run at the normal duration.
    qreal m_releaseSpeed = 12;

    SwipeTracker m_swipe;

    std::unique_ptr<FingerWatch> m_fingerWatch;
    QTimer *m_prewarmTimer;
    bool m_prewarmed = false;
    bool m_watchingSwipe = false;
    QPointF m_swipeDelta;
    bool m_swipeAxisLocked = false;
    bool m_swipeVertical = false;
    qreal m_endDistance = 0;
    qreal m_overshoot = 0;

    int m_fingerCount = 3;
    qreal m_distanceThreshold = 0.5;
    qreal m_flickVelocity = 2.5;
};

} // namespace KWin
