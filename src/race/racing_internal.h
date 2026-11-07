/*
 * RodLegacy - Constants and helpers shared by the Racing source files.
 *
 * Created: 2026-09-29
 * SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE)
 */

#pragma once

#include <SDL.h>

#include <algorithm>

#include "parsers/libp.h"
#include "race/race_sim.h"

namespace racing_internal {

inline constexpr int kForwardRows = 15;
inline constexpr int kTrackSegments = srrace::TRACK_SEGMENTS;

// This surface sits at screen y = 14, so every screen-space Y from the original is converted.
inline constexpr int kViewOffsetY = 14;
inline constexpr int kHorizonY = 60 - kViewOffsetY;    // ProjectForwardY base, screen 60
inline constexpr int kClipTop = 18 - kViewOffsetY;     // forward viewport clip, screen 18..99
inline constexpr int kClipBottom = 99 - kViewOffsetY;
// The Aqueduct's two clip windows: the view, and the mirror glass FUN_0023b44a sets (x 0xf2..0x13d, y 0x16..0x2b).
inline constexpr SDL_Rect kAqueductViewClip = {0, kClipTop, 320, kClipBottom - kClipTop + 1};
// The roof mirror's glass, screen coordinates (jdraw.c SetMirrorClip).
inline constexpr int kMirrorLeft = 0xf2;
inline constexpr int kMirrorRight = 0x13d;
inline constexpr int kMirrorTop = 0x16;
inline constexpr int kMirrorBottom = 0x2b;
inline constexpr SDL_Rect kAqueductMirrorClip = {0xf2, 0x16 - kViewOffsetY, 0x13d - 0xf2 + 1, 0x2b - 0x16 + 1};
inline constexpr int kRoadCenterLat = 2400;

inline constexpr SDL_Color kSkyColor = {0, 0, 0, 255};
inline constexpr SDL_Color kDashWhite = {235, 235, 235, 255};
inline constexpr SDL_Color kDashYellow = {235, 215, 40, 255};
inline constexpr SDL_Color kArchColor = {180, 32, 32, 255};

// The Amiga colour, or with the DOS art the DOS pen.
inline SDL_Color RaceColor(SDL_Color amiga, int dosPen) {
    // SR2.EXE's race pens and palette are SR1's.
    if (!SrLibDos()) return amiga;
    const SrLibColor& c = DOS_PALETTE[dosPen];
    return {c.r, c.g, c.b, 255};
}
inline SDL_Color GrassColor() { return RaceColor({0, 112, 0, 255}, 9); }
inline SDL_Color RoadColor() { return RaceColor({0, 0, 0, 255}, 1); }
inline SDL_Color CurbColor() { return RaceColor({170, 170, 170, 255}, 4); }
inline SDL_Color TownWallGreyColor() { return RaceColor({0x99, 0x99, 0x99, 255}, 3); }
inline SDL_Color TownWallDarkColor() { return RaceColor({0x33, 0x33, 0x33, 255}, 2); }
inline SDL_Color TownUpperColor() { return RaceColor({0xEE, 0xEE, 0xEE, 255}, 4); }

// Rendering stays at GAME_FPS and samples the sim, which steps at the race speed setting.
inline float StepSeconds() {
    return 1.0f / static_cast<float>(srrace::SimHz());
}

inline int ClampInt(int v, int lo, int hi) {
    return std::max(lo, std::min(hi, v));
}

// Grows with distance, 0 = nearest. Frames may be authored either way, so the nearest is the largest by area.
inline int SelectFrameIndexForDistance(const SpriteAnimationInfo* anim, int sr) {
    const int last = anim->frameCount - 1;
    const int srClamped = ClampInt(sr, 0, last);
    const SpriteRect& f0 = anim->frames[0];
    const SpriteRect& fN = anim->frames[last];
    const bool smallestFirst = (fN.w * fN.h) > (f0.w * f0.h);
    return smallestFirst ? (last - srClamped) : srClamped;
}

}
