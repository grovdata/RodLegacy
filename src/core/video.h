/*
 * RodLegacy - Window scale and fullscreen: whole-number scales of 320x200 that fit the display.
 *
 * Created: 2026-10-12
 * SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE)
 */

#pragma once

#include <algorithm>

namespace video {

constexpr int kDefaultScale = 4;

// The largest whole-number scale whose window fits the usable area of the window's display.
int MaxScale();
// Pure part of MaxScale: usable area and title bar height in screen points, picture 320 x screenH.
inline int MaxScaleFor(int usableW, int usableH, int titleBar, int screenH = 200) {
    const int s = std::min(usableW / 320, (usableH - titleBar) / screenH);
    return s < 1 ? 1 : s;
}

int Scale();
// Clamped to 1..MaxScale(). Resizes and recentres the window; in fullscreen it takes effect on leaving it.
void SetScale(int scale);

bool Fullscreen();
void SetFullscreen(bool on);

// 4:3 shows 320x200 as a CRT did, each pixel 1.2 times taller. Saved per platform, off by default.
void LoadAspect(bool dos);
bool Aspect43();
void SetAspect43(bool on);
// Height of the picture on screen in game pixels: 240 with 4:3, else 200.
int ScreenHeight();

// config.txt: window_scale (0 when unset) and fullscreen.
int SavedScale();
bool SavedFullscreen();
void Save();

}
