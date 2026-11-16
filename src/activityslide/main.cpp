/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "activityslideeffect.h"

namespace KWin
{

KWIN_EFFECT_FACTORY_SUPPORTED(ActivitySlideEffect,
                              "metadata.json",
                              return ActivitySlideEffect::supported();)

} // namespace KWin

#include "main.moc"
