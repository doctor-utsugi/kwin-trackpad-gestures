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

// Newer KWin returns bool from paintScreen and paintWindow, and SceneView takes a RenderDevice.
#if TPX_PAINT_RETURNS_BOOL
#define TPX_PAINT_RESULT bool
#define TPX_PAINT(call) return call
#define TPX_PAINT_DONE return true
#else
#define TPX_PAINT_RESULT void
#define TPX_PAINT(call) call; return
#define TPX_PAINT_DONE return
#endif

#if TPX_SCENEVIEW_RENDERDEVICE
// A null device makes Scene::renderer() return null and crashes the paint.
#include <compositor.h>
#define TPX_SCENEVIEW_EXTRA_ARGS , KWin::Compositor::self()->primaryDevice()
#else
#define TPX_SCENEVIEW_EXTRA_ARGS
#endif
