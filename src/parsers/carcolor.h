/*
 * RodLegacy - Car paint colours: StandardCarColor and its palette ramps.
 *
 * Created: 2024-07-17
 * SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE)
 */

#pragma once
#include <vector>
#include <cstdint>

enum StandardCarColor {
    CarColorRed,
    CarColorCyan,
    CarColorLightGreen,
    CarColorMagenta,
    CarColorNavy,
    CarColorGrey,
    CarColorPurple,
    CarColorTeal,
    CarColorGoldenBrown,
    CarColorMaroon,
    CarColorOrange,
    CarColorDarkGreen,
    CarColorTurquoise,
    CarColorCount,
    // Only The King's car uses paint 13, so it stays outside CarColorCount.
    CarColorKing = CarColorCount
};

#define PAL_CAR_COLOR_RED          {0x0810, 0x0911, 0x0B21, 0x0D22, 0x0F32, 0x0F44, 0x0F65, 0x0F87, 0x0F98}
#define PAL_CAR_COLOR_CYAN         {0x0188, 0x0199, 0x02BB, 0x02DD, 0x03FF, 0x04FF, 0x06FF, 0x08FF, 0x09FF}
#define PAL_CAR_COLOR_LIGHT_GREEN  {0x0180, 0x0191, 0x02B1, 0x02D2, 0x03F2, 0x04F4, 0x06F5, 0x08F7, 0x09F8}
#define PAL_CAR_COLOR_MAGENTA      {0x0818, 0x0919, 0x0B2B, 0x0D2D, 0x0F3F, 0x0F4F, 0x0F6F, 0x0F8F, 0x0F9F}
#define PAL_CAR_COLOR_NAVY         {0x0018, 0x0119, 0x012B, 0x022D, 0x023F, 0x044F, 0x056F, 0x078F, 0x089F}
#define PAL_CAR_COLOR_GREY         {0x0666, 0x0777, 0x0888, 0x0999, 0x0AAA, 0x0BBB, 0x0CCC, 0x0DDD, 0x0EEE}
#define PAL_CAR_COLOR_PURPLE       {0x0539, 0x054A, 0x065A, 0x076B, 0x087C, 0x098D, 0x0AAD, 0x0BBE, 0x0DDF}
#define PAL_CAR_COLOR_TEAL         {0x0066, 0x0066, 0x0088, 0x0099, 0x00BB, 0x00CC, 0x00EE, 0x00FF, 0x09FF}
#define PAL_CAR_COLOR_GOLDEN_BROWN {0x0640, 0x0751, 0x0962, 0x0A73, 0x0C94, 0x0DB5, 0x0DC6, 0x0EE7, 0x0FF9}
#define PAL_CAR_COLOR_MAROON       {0x0633, 0x0744, 0x0844, 0x0A55, 0x0B67, 0x0C99, 0x0EBA, 0x0FDC, 0x0FFD}
#define PAL_CAR_COLOR_ORANGE       {0x0830, 0x0A30, 0x0D40, 0x0F40, 0x0F60, 0x0F70, 0x0F90, 0x0FD0, 0x0FFD}
#define PAL_CAR_COLOR_DARK_GREEN   {0x0060, 0x0171, 0x0281, 0x0492, 0x05A3, 0x07C4, 0x08D6, 0x0AE7, 0x0CF9}
#define PAL_CAR_COLOR_TURQUOISE    {0x0063, 0x0064, 0x0085, 0x0096, 0x00B7, 0x00C8, 0x00D9, 0x00FB, 0x00FD}
#define PAL_CAR_COLOR_KING         {0x0023, 0x0034, 0x0245, 0x0256, 0x0267, 0x0389, 0x06BC, 0x07DD, 0x09FF}

// The DOS games have only the first 6 paints. Set for the DOS version.
inline bool g_dosPaints = false;
constexpr int kDosPaintCount = 6;

// The DOS paint nearest to an Amiga-only one, by its dark shade; the King's paint is left alone.
inline StandardCarColor NearestDosPaint(StandardCarColor col) {
    static constexpr StandardCarColor kNearest[CarColorCount] = {
        CarColorRed, CarColorCyan, CarColorLightGreen, CarColorMagenta, CarColorNavy, CarColorGrey,
        CarColorMagenta, CarColorCyan, CarColorRed, CarColorRed, CarColorRed, CarColorLightGreen, CarColorCyan};
    return col >= 0 && col < CarColorCount ? kNearest[col] : col;
}

std::vector<uint16_t> GetStandardCarColor(StandardCarColor col);

// The racing views paint a car with one colour, not the 9-shade ramp. It equals the ramp's
// first shade except for magenta and grey.
uint16_t GetCarRaceColor(StandardCarColor col);