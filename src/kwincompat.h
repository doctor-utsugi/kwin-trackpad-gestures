/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <chrono>

// KWin 6.7 dropped the presentation time from prePaintScreen and prePaintWindow,
// and animationTime() returns std::chrono::milliseconds instead of a number.
#if KWIN_VERSION_NUMBER >= 0x060700
#define TPX_PRESENT_TIME_PARAM
#define TPX_PRESENT_TIME_ARG
#define TPX_MS(duration) int((duration).count())
#else
#define TPX_PRESENT_TIME_PARAM , std::chrono::milliseconds presentTime
#define TPX_PRESENT_TIME_ARG , presentTime
#define TPX_MS(duration) int(duration)
#endif
