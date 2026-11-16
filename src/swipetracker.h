/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QElapsedTimer>
#include <QList>

namespace KWin
{

// Records the progress of a realtime swipe and decides, when the fingers lift,
// whether it should complete: past a distance threshold, or by a fast flick.
class SwipeTracker
{
public:
    SwipeTracker()
    {
        m_clock.start();
    }

    void reset()
    {
        m_samples.clear();
        m_lastProgress = 0;
    }

    bool isEmpty() const
    {
        return m_samples.isEmpty();
    }

    qreal lastProgress() const
    {
        return m_lastProgress;
    }

    void record(qreal progress)
    {
        const qint64 now = m_clock.elapsed();
        m_samples.append({now, progress});
        while (m_samples.size() > 2 && now - m_samples.first().time > s_velocityWindowMs) {
            m_samples.removeFirst();
        }
        m_lastProgress = progress;
    }

    // Progress units per second over the last few samples, 0 if the fingers had stopped.
    qreal velocity() const
    {
        if (m_samples.size() < 2 || m_clock.elapsed() - m_samples.last().time > s_restMs) {
            return 0;
        }
        const Sample &first = m_samples.first();
        const Sample &last = m_samples.last();
        const qint64 dt = last.time - first.time;
        if (dt <= 0) {
            return 0;
        }
        return (last.progress - first.progress) * 1000.0 / dt;
    }

    bool shouldComplete(qreal distanceThreshold, qreal flickVelocity) const
    {
        const qreal v = velocity();
        if (v >= flickVelocity) {
            return true;
        }
        if (v <= -flickVelocity) {
            return false;
        }
        return m_lastProgress >= distanceThreshold;
    }

private:
    struct Sample {
        qint64 time;
        qreal progress;
    };

    // Samples older than this, counted back from the newest one, don't count towards the velocity.
    static constexpr qint64 s_velocityWindowMs = 100;
    // If the fingers rested this long before lifting, the swipe is not a flick.
    static constexpr qint64 s_restMs = 80;

    QElapsedTimer m_clock;
    QList<Sample> m_samples;
    qreal m_lastProgress = 0;
};

} // namespace KWin
