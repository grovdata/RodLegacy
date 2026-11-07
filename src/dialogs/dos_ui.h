/*
 * RodLegacy - Street Rod DOS dialog colours: SR.EXE's EGA scheme (DS:03A0) in place of the Amiga's UI colours.
 *
 * Created: 2026-10-20
 * SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE)
 */

#pragma once

#include <SDL.h>

#include "parsers/libp.h"

// A panel takes the colour scheme its DOS screen names (SR.EXE and SR2.EXE share the table); buttons are scheme 3,
// the default one scheme 4. Colours that are not the Amiga's dialog colours pass through.
namespace dosui {

// Off: the Amiga's dialog colours stay in DOS mode.
inline bool On() { return SrLibDos(); }

// DialogConfig::dosScheme: kAuto follows the Amiga look, green panels kGreen and grey ones kGrey.
enum Scheme { kAuto = -1, kGreen = 1, kMessage = 7, kWhite = 14, kGrey = 15 };

inline SDL_Color Pen(int pen) {
    const SrLibColor c = SrLibDosSr2() ? DosPaletteFromRegisters(DOS_SR2_SCREEN_REGS)[pen] : DOS_PALETTE[pen];
    return {c.r, c.g, c.b, 255};
}
inline bool Is(SDL_Color c, int r, int g, int b) { return c.a > 0 && c.r == r && c.g == g && c.b == b; }
inline bool AmigaGrey(SDL_Color c) { return Is(c, 0x90, 0x90, 0x90); }
inline bool AmigaGreen(SDL_Color c) { return Is(c, 0, 208, 0); }

// {text, fill, line} pens.
struct Look { int text, fill, line; };
inline Look SchemeLook(int scheme) {
    switch (scheme) {
        case kGrey: return {1, 5, 4};
        case kMessage:
        case kWhite: return {1, 4, 1};
        default: return {13, 9, 15};
    }
}
inline int Resolve(int scheme, SDL_Color amigaFill) {
    return scheme != kAuto ? scheme : AmigaGrey(amigaFill) ? kGrey : kGreen;
}

inline SDL_Color PanelFill(int scheme, SDL_Color c) {
    return On() && (AmigaGrey(c) || AmigaGreen(c)) ? Pen(SchemeLook(scheme).fill) : c;
}
inline SDL_Color Frame(int scheme, SDL_Color c) {
    return On() && (Is(c, 255, 255, 255) || Is(c, 0, 111, 239)) ? Pen(SchemeLook(scheme).line) : c;
}
inline SDL_Color PanelText(int scheme, SDL_Color c) {
    return On() && (Is(c, 0, 0, 0) || Is(c, 255, 255, 255)) ? Pen(SchemeLook(scheme).text) : c;
}
inline SDL_Color ButtonFill(SDL_Color c) { return On() && AmigaGrey(c) ? Pen(5) : c; }
inline SDL_Color ButtonFrame(bool isDefault, SDL_Color fill, SDL_Color c) {
    return On() && AmigaGrey(fill) ? Pen(isDefault ? 4 : 1) : c;
}

}
