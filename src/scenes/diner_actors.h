/*
 * RodLegacy - The diner's waitress and phone guy animation tables, from the original.
 *
 * Created: 2026-09-07
 * SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE)
 */

#pragma once
#include <cstdint>

// Both actors are one-shot sequences, not loops.
namespace srdiner {

// 84 steps, 1-based frames into an 11-frame sheet. Ends on frame 11, the standing pose.
inline constexpr uint8_t kWaitressFrames[84] = {
    4, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 9, 9, 10, 10, 1, 1, 2, 2, 3, 3, 4,
    4, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 9, 9, 10, 10, 1, 1, 2, 2, 3, 3, 4,
    4, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 9, 9, 10, 10, 1, 1, 2, 2, 3, 3, 4,
    4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 11
};
inline constexpr int kWaitressSteps = 84;
inline constexpr int kWaitressFrameCount = 11;
inline constexpr int kWaitressColumns = 6;

// She decelerates into her stop on the way in and accelerates away on the way out.
struct WaitressRun { int count; int dx; };
inline constexpr WaitressRun kWaitressRuns[2][3] = {
    {{78, 3}, {3, 2}, {3, 1}},     // dir 0: in from -40, stops at 203
    {{4, -1}, {3, -2}, {77, -3}},  // dir 1: out from 200, leaves at -41
};
inline constexpr int kWaitressStartX[2] = {-40, 200};

inline constexpr int WaitressX(int dir, int step) {
    int x = kWaitressStartX[dir];
    for (const WaitressRun& run : kWaitressRuns[dir]) {
        const int n = step < run.count ? step : run.count;
        x += n * run.dx;
        step -= n;
        if (step <= 0) break;
    }
    return x;
}

// Deviation, with extra_animations on: she stops once on the way in. 3 px steps, so the stop is the nearest step.
// The still pose is the last frame of the other sheet (lib.p 335); 336's frame 11 is mid-stride.
inline constexpr int kWaitressPauseX = 129;
inline constexpr float kWaitressPauseMs = 3000.0f;
inline constexpr uint8_t kWaitressStandFrame = 11;
inline constexpr int kWaitressStandSheet = 1;  // sheet order is {336, 335}

inline constexpr int WaitressPauseStep(int targetX) {
    int best = 0;
    int bestErr = 1 << 30;
    for (int s = 0; s < kWaitressSteps; ++s) {
        int err = WaitressX(0, s) - targetX;
        if (err < 0) err = -err;
        if (err < bestErr) { bestErr = err; best = s; }
    }
    return best;
}

// 44 steps over 20 frames, 0-9 on the first sheet and 10-19 on the second, 5x2 each.
inline constexpr uint8_t kGuyFrames[44] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 6,
    9, 10, 11, 12, 13, 14, 15, 16, 17, 16, 15, 14, 13, 12,
    10, 11, 12, 13, 14, 15, 18, 19, 18, 15, 14, 13, 12,
    10, 11, 12, 13, 14, 15, 0
};
inline constexpr int kGuySteps = 44;
// Hold, in animation steps, looked up by frame number rather than by step.
inline constexpr uint8_t kGuyHold[20] = {
    2, 2, 2, 4, 2, 2, 2, 4, 2, 2, 6, 2, 2, 4, 2, 8, 2, 4, 2, 6
};

// The rows differ in height and the sprite is bottom-aligned, so its top edge moves with the row.
inline constexpr int kGuyX = 187;
inline constexpr int kGuyBottomY = 124;
inline constexpr int kGuyFrameW = 40;
inline constexpr int kGuyRowH[2] = {60, 64};

inline constexpr int kWaitressY = 68;

// DOS Street Rod 2's car-hop: in on a 6-column sheet, out on a 10-column one, 32x52 cells. 77 steps of 5 ticks at
// 72.8 Hz; 1-based frames; runs {steps, dx}.
inline constexpr int kSr2WaitressSteps = 77;
inline constexpr uint8_t kSr2WaitressFrames[2][77] = {
    {6, 5, 4, 3, 2, 1, 6, 5, 4, 3, 2, 1, 6, 5, 4, 3, 2, 1, 6, 5, 4, 3, 2, 1, 6, 5, 4, 3, 2, 1, 6, 5, 4, 3, 2, 1,
     6, 5, 4, 3, 2, 1, 6, 5, 4, 3, 2, 1, 6, 5, 4, 3, 2, 1, 6, 5, 4, 3, 2, 1, 6, 5, 4, 3, 2, 1, 6, 5, 4, 3, 2, 1,
     7, 8, 9, 10, 11},
    {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 4, 5, 6, 7, 8, 9, 10, 4, 5, 6, 7, 8, 9, 10, 4, 5, 6, 7, 8, 9, 10, 4, 5, 6, 7,
     8, 9, 10, 4, 5, 6, 7, 8, 9, 10, 4, 5, 6, 7, 8, 9, 10, 4, 5, 6, 7, 8, 9, 10, 4, 5, 6, 7, 8, 9, 10, 4, 5, 6, 7,
     8, 9, 10, 4, 5, 6, 7},
};
inline constexpr WaitressRun kSr2WaitressRuns[2][3] = {
    {{71, -3}, {3, -2}, {3, 0}},
    {{4, 0}, {3, 2}, {70, 3}},
};
inline constexpr int kSr2WaitressStartX[2] = {0x140, 0x68};
inline constexpr int kSr2WaitressY = 0x52;
inline constexpr int kSr2WaitressColumns[2] = {6, 10};
inline constexpr float kSr2WaitressStepMs = 5 * 1000.0f / 72.8f;

inline constexpr int Sr2WaitressX(int dir, int step) {
    int x = kSr2WaitressStartX[dir];
    for (const WaitressRun& run : kSr2WaitressRuns[dir]) {
        const int n = step < run.count ? step : run.count;
        x += n * run.dx;
        step -= n;
        if (step <= 0) break;
    }
    return x;
}

// DOS: the juke-box dancer, 7x2 cells of 40x50. {cell, PIT ticks at 72.8 Hz} per step.
inline constexpr uint8_t kDosGuySteps[31][2] = {
    {8, 15}, {9, 15}, {10, 22}, {11, 15}, {12, 37}, {11, 15}, {12, 45}, {11, 15}, {10, 15}, {9, 15}, {8, 15}, {3, 90}, {2, 15}, {0, 15}, {1, 30}, {0, 15}, {2, 7}, {3, 75}, {5, 15}, {6, 30}, {13, 15}, {6, 15}, {5, 15}, {3, 90}, {2, 15}, {0, 15}, {1, 30}, {0, 15}, {2, 7}, {4, 15}, {7, 15}
};
inline constexpr int kDosGuyRestCell = 7;
inline constexpr int kDosGuySheet = 225;
inline constexpr int kDosGuyX = 184;
inline constexpr int kDosGuyY = 73;
inline constexpr int kDosGuyCellW = 40;
inline constexpr int kDosGuyCellH = 50;
inline constexpr float kDosTickMs = 1000.0f / 72.8f;

}
