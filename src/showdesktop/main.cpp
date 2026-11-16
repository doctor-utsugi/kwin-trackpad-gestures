/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "trackpadshowdesktopeffect.h"

namespace KWin
{

KWIN_EFFECT_FACTORY_SUPPORTED(TrackpadShowDesktopEffect,
                              "metadata.json",
                              return TrackpadShowDesktopEffect::supported();)

} // namespace KWin

#include "main.moc"
