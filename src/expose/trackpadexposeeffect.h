/*
    SPDX-FileCopyrightText: 2021 Vlad Zahorodnii <vlad.zahorodnii@kde.org>
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "effect/quickeffect.h"
#include "swipetracker.h"

#include <QList>
#include <QUuid>

class QAction;

namespace KWin
{

// Present Windows for the current desktop, opened and closed by a three-finger
// touchpad swipe whose progress drives the layout animation in real time.
class TrackpadExposeEffect : public QuickSceneEffect
{
    Q_OBJECT
    Q_PROPERTY(int animationDuration READ animationDuration NOTIFY animationDurationChanged)
    Q_PROPERTY(qreal maxSpeed READ maxSpeed NOTIFY maxSpeedChanged)
    Q_PROPERTY(bool ignoreMinimized READ ignoreMinimized CONSTANT)
    Q_PROPERTY(qreal partialActivationFactor READ partialActivationFactor NOTIFY partialActivationFactorChanged)
    Q_PROPERTY(bool gestureInProgress READ gestureInProgress NOTIFY gestureInProgressChanged)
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

    int animationDuration() const;
    qreal maxSpeed() const;
    bool ignoreMinimized() const;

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
    void partialActivationFactorChanged();
    void gestureInProgressChanged();
    void searchTextChanged();
    void selectedIdsChanged();

private:
    void onUpProgress(qreal progress);
    void onDownProgress(qreal progress);
    void onUpReleased();
    void onDownReleased();

    void partialActivate(qreal factor);
    void partialDeactivate(qreal factor);
    void realDeactivate();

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

    SwipeTracker m_swipe;

    int m_fingerCount = 3;
    qreal m_distanceThreshold = 0.5;
    qreal m_flickVelocity = 2.5;
};

} // namespace KWin
