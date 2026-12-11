/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "trackpadvolumeeffect.h"

namespace KWin
{

KWIN_EFFECT_FACTORY_SUPPORTED(TrackpadVolumeEffect,
                              "metadata.json",
                              return TrackpadVolumeEffect::supported();)

} // namespace KWin

#include "main.moc"
