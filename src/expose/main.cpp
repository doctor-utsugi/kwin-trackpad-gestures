/*
    SPDX-FileCopyrightText: 2021 Vlad Zahorodnii <vlad.zahorodnii@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "trackpadexposeeffect.h"

namespace KWin
{

KWIN_EFFECT_FACTORY_SUPPORTED(TrackpadExposeEffect,
                              "metadata.json",
                              return TrackpadExposeEffect::supported();)

} // namespace KWin

#include "main.moc"
