/*
 * RodLegacy - The Amiga main font, read from the Street_Rod executable, and its special glyphs.
 *
 * Created: 2026-08-10
 * SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE)
 */

#pragma once

#include <cstdint>
#include <vector>

#include "gfx/SFont.h"

// Glyphs used as scroll-list button icons in dialogs.
constexpr char MAIN_FONT_SCROLL_UP     = '\x5B'; // '[' single up arrow: scroll up one line
constexpr char MAIN_FONT_SCROLL_TOP    = '\x5C'; // '\' double up arrow: jump to top
constexpr char MAIN_FONT_SCROLL_DOWN   = '\x5D'; // ']' single down arrow: scroll down one line
constexpr char MAIN_FONT_SCROLL_BOTTOM = '\x5E'; // '^' double down arrow: jump to bottom

// nullptr if the font data is missing or bad; keep the existing font then.
SFont_Font* LoadMainFontFromExe(const std::vector<uint8_t>& srExeData, bool sr2 = false);

// The DOS font in SR.EXE at seg:off: 91 glyphs from 0x20 of {u8 advance, u8 rows[8]}, MSB left.
// nullptr if the exe is missing or too short.
SFont_Font* LoadDosFontFromExe(const std::vector<uint8_t>& unpackedExe, uint16_t seg = 0x0E9F, uint16_t off = 0);
