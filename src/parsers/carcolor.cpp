#include "parsers/carcolor.h"
#include "parsers/libp.h"
#include <SDL.h>

uint16_t GetCarRaceColor(StandardCarColor col) {
    static const uint16_t kRaceColors[] = {
        0x0810,  // red
        0x0188,  // cyan
        0x0180,  // light green
        0x0F0F,  // magenta   - not the ramp's 0x0818
        0x0018,  // navy
        0x0888,  // grey      - not the ramp's 0x0666
        0x0539,  // purple
        0x0066,  // teal
        0x0640,  // golden brown
        0x0633,  // maroon
        0x0830,  // orange
        0x0060,  // dark green
        0x0063,  // turquoise
        0x0023,  // The King
    };
    const int i = static_cast<int>(col);
    if (i < 0 || i >= static_cast<int>(std::size(kRaceColors))) {
        return kRaceColors[CarColorRed];
    }
    return kRaceColors[i];
}

 static std::vector<uint16_t> AmigaRamp(StandardCarColor col) {
    switch (col) {
        case CarColorRed:
            return std::vector<uint16_t>(PAL_CAR_COLOR_RED);
        case CarColorCyan:
            return std::vector<uint16_t>(PAL_CAR_COLOR_CYAN);
        case CarColorLightGreen:
            return std::vector<uint16_t>(PAL_CAR_COLOR_LIGHT_GREEN);
        case CarColorMagenta:
            return std::vector<uint16_t>(PAL_CAR_COLOR_MAGENTA);
        case CarColorNavy:
            return std::vector<uint16_t>(PAL_CAR_COLOR_NAVY);
        case CarColorGrey:
            return std::vector<uint16_t>(PAL_CAR_COLOR_GREY);
        case CarColorPurple:
            return std::vector<uint16_t>(PAL_CAR_COLOR_PURPLE);
        case CarColorTeal:
            return std::vector<uint16_t>(PAL_CAR_COLOR_TEAL);
        case CarColorGoldenBrown:
            return std::vector<uint16_t>(PAL_CAR_COLOR_GOLDEN_BROWN);
        case CarColorMaroon:
            return std::vector<uint16_t>(PAL_CAR_COLOR_MAROON);
        case CarColorOrange:
            return std::vector<uint16_t>(PAL_CAR_COLOR_ORANGE);
        case CarColorDarkGreen:
            return std::vector<uint16_t>(PAL_CAR_COLOR_DARK_GREEN);
        case CarColorTurquoise:
            return std::vector<uint16_t>(PAL_CAR_COLOR_TURQUOISE);
        case CarColorKing:
            return std::vector<uint16_t>(PAL_CAR_COLOR_KING);
        default:
            // Never empty: callers index the result directly, and save files carry a raw colour index.
            return std::vector<uint16_t>(PAL_CAR_COLOR_RED);
    }
}

// The DOS games paint a car with palette entries 6 and 7 = PAINT[colour] (SR1 DS:50C2, SR2 DS:4D1E), EGA colours,
// which go in the ramp steps the DOS sprites read.
std::vector<uint16_t> GetStandardCarColor(StandardCarColor col) {
    std::vector<uint16_t> ramp = AmigaRamp(col);
    static constexpr uint16_t kDosPaint[kDosPaintCount][2] = {
        {0x0A00, 0x0F55}, {0x00AA, 0x05FF}, {0x00A0, 0x05F5}, {0x0A0A, 0x0F5F}, {0x000A, 0x055F}, {0x0AAA, 0x0FFF}};
    if (g_dosPaints && col >= 0 && col < kDosPaintCount) {
        ramp[DOS_CAR_RAMP_DARK] = kDosPaint[col][0];
        ramp[DOS_CAR_RAMP_LIGHT] = kDosPaint[col][1];
    }
    return ramp;
}
