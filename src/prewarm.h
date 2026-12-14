/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "effect/effecthandler.h"

namespace KWin
{

// Trackpad Exposé prepares its view while fingers rest, before the swipe has a direction.
// A swipe effect that hears about the swipe first ignores that prepared view.
inline bool otherEffectHoldsScreen()
{
    const Effect *effect = effects->activeFullScreenEffect();
    return effect && !effect->property("prewarming").toBool();
}

} // namespace KWin
