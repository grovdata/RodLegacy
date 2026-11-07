/*
 * RodLegacy - Engine bay geometry from the original's position tables: part, screw and wire rects for the bay
 * screen.
 *
 * Created: 2026-09-04
 * SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE)
 */

#pragma once

#include <SDL.h>
#include <functional>
#include "car/car_system.h"
#include "parsers/libp.h"

// Absolute 320x200 screen space. The tables store a bottom-left anchor, so pass the drawn bitmap's rect;
// only its w/h are read.
SDL_Rect EngineBodyRect(SDL_Rect asset, CarEngine_t engine);
SDL_Rect ManifoldBodyRect(SDL_Rect asset, ManifoldType manifold);

// Two 88px-wide bodies: the triple 2-barrel always, and the 2-barrel on a V6 block.
bool ManifoldBodyIsNarrow(ManifoldType manifold, CarEngine_t engine);
SDL_Rect EngineWireRect(SDL_Rect asset, CarEngine_t engine);

SDL_Rect CarbBodyRect(SDL_Rect asset, ManifoldType manifold, CarEngine_t engine, int carbIndex);

// Five drawn parts: 0=engine, 1=manifold, 2..4=carburetor 0..2 - one per
// pointer on the original's car struct.
constexpr int kEngineBayPartSlots = 2 + kMaxCarburetors;

// 0=engine, 1=manifold-left, 2=manifold-right, 3..5=carb 0..2, 6..8 the DOS carbs' second bolts. x is the sprite's
// left edge, y its bottom, so a screw whose visible crop shrinks stays seated.
constexpr int kEngineBayScrewCount = 9;
// The carb a screw holds, or -1.
inline int EngineBayScrewCarb(int screwIndex) {
    return screwIndex >= 6 ? screwIndex - 6 : screwIndex >= 3 ? screwIndex - 3 : -1;
}
int EngineBayFirstScrew(int partSlot);
int EngineBayScrewCount(int partSlot);
int EngineBayScrew(int partSlot, int n);  // its n-th screw, n < EngineBayScrewCount
int EngineBayScrewPart(int screwIndex);
bool EngineBayScrewExists(int screwIndex);  // DOS carbs have a second bolt, Amiga ones don't
SDL_Point EngineBayScrewAnchor(int screwIndex, CarEngine_t engine, ManifoldType manifold,
                               CarburetorType carb);
SDL_Rect EngineBayScrewZone(SDL_Point anchor);

// Only 3 engine bodies exist for 9 engines; the 2-barrel manifold's body depends on the block.
AmigaLibAsset EngineBodyAsset(CarEngine_t type);
AmigaLibAsset ManifoldBodyAsset(ManifoldType type, CarEngine_t engine);
AmigaLibAsset CarbBodyAsset(CarburetorType type);

// What each slot shows. A part still being fitted counts before the car has it.
struct BayParts {
    CarEngine_t engine = CarEngineGM_V6;
    ManifoldType manifold = MANIFOLD_2BARREL;
    CarburetorType carbs[kMaxCarburetors] = {CARB_2BARREL, CARB_2BARREL, CARB_2BARREL};
};

struct BayArt {
    AmigaLibAsset asset;
    SDL_Rect rect;
};

// The whole bay for one set of parts: every position goes through here.
struct BayLayout {
    BayArt parts[kEngineBayPartSlots];  // engine, manifold, carbs
    BayArt wire[2];                     // plugged in, pulled
    SDL_Point screws[kEngineBayScrewCount];
};

// An asset's art size; only w/h are read.
using BayArtSize = std::function<SDL_Rect(AmigaLibAsset)>;
BayLayout ComputeBayLayout(const BayParts& parts, const BayArtSize& size);

// The bay window and the area parts and screws are clipped to while they move.
SDL_Rect EngineBayBounds();
SDL_Rect EngineBayMask();
