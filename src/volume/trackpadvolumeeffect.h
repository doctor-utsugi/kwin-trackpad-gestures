/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "effect/effect.h"

class QAction;
class QTimer;

namespace KWin
{

// Four-finger swipe up or down changes the volume as the fingers move: one step
// for each stretch of the swipe, taken back if the fingers come back. The steps go
// through Plasma's own volume shortcuts, so its on-screen display shows them.
// KWin's Overview uses the same swipes, so it has to be off for this to be usable.
class TrackpadVolumeEffect : public Effect
{
    Q_OBJECT

public:
    TrackpadVolumeEffect();

    static bool supported();
    bool isActive() const override;

private:
    void onProgress(qreal progress, int direction);
    void reset();
    void step(int direction);

    QAction *m_upAction;
    QAction *m_downAction;
    QTimer *m_idle;
    int m_steps = 0;
};

} // namespace KWin
