/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "effect/effect.h"

#include <QList>
#include <QString>

class QAction;
class QTimer;

namespace KWin
{

// Runs the gestures listed in the Gestures entry of [Effect-trackpadactions], a JSON
// array written by trackpad-gestures-config. Volume and brightness step as the
// fingers move; shortcuts and commands run when the swipe is released.
class TrackpadActionsEffect : public Effect
{
    Q_OBJECT

public:
    TrackpadActionsEffect();
    ~TrackpadActionsEffect() override;

    static bool supported();
    void reconfigure(ReconfigureFlags) override;
    bool isActive() const override;

private:
    struct Binding {
        int fingers = 3;
        SwipeDirection direction = SwipeDirection::Up;
        QString action;
        QString component;
        QString shortcut;
        QString command;
        QAction *trigger = nullptr;
        int steps = 0;
    };

    void clear();
    void onProgress(Binding &binding, qreal progress);
    void onRelease(Binding &binding);
    void step(const Binding &binding, int sign);

    QList<Binding *> m_bindings;
    QTimer *m_idle;
};

} // namespace KWin
