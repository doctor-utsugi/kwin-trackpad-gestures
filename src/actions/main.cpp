/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "trackpadactionseffect.h"

namespace KWin
{

KWIN_EFFECT_FACTORY_SUPPORTED(TrackpadActionsEffect,
                              "metadata.json",
                              return TrackpadActionsEffect::supported();)

} // namespace KWin

#include "main.moc"
