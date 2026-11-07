/*
 * RodLegacy - Street Rod's DOS road-side art: SR.EXE's line shapes, sign sheets and banners
 * (port/spec/race_render.md 4.11).
 *
 * Created: 2026-10-20
 * SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE)
 */

#include "race/racing.h"
#include "race/racing_internal.h"

#include <algorithm>

#include "core/state.h"
#include "parsers/carcolor.h"

using namespace racing_internal;

namespace {

// The view the shapes are clipped to: rows 18..101, surface coordinates.
const SDL_Rect kDosViewClip = {0, 0x12 - kViewOffsetY, GAME_WIDTH, 0x65 - 0x12 + 1};

// {srcx, w, h} of the seven sizes in a 264x43 sign sheet, far to near.
constexpr int kSignSize[7][3] = {{256, 8, 8}, {240, 16, 13}, {208, 32, 19}, {168, 40, 24},
                                 {120, 48, 30}, {64, 56, 37}, {0, 64, 43}};

// Banner post thickness - 1, by row.
constexpr int kPostWidth[15] = {8, 6, 5, 4, 3, 2, 2, 2, 1, 1, 1, 0, 0, 0, 0};

int SizeForDepth(int depth, int largest) { return std::clamp(9 - depth, 0, largest); }

}

void Racing::LoadDosShapes() {
    AssetManager& assets = state.GetAssets();
    if (SrLibDosSr2()) {
        dosAqShapes = ParseDosSr2ShapesB(assets.GetDosSr2Shp(),
                                         assets.ReadDosExe(AssetManager::kDosSr2Dgroup, 0x80A2, 26 * 8));
    }
    // SR2: the SR2_SHP set id is SR1's shape type.
    dosShapes = SrLibDosSr2()
        ? ParseDosSr2Shapes(assets.GetDosSr2Shp(), assets.ReadDosExe(AssetManager::kDosSr2Dgroup, 0x80A2, 26 * 8))
        : ParseDosShapes(assets.GetDosSrExeUnpacked());
}

void Racing::DosBlit(Bitmap* pic, SDL_Rect src, int dstX, int dstY) {
    SDL_Surface* s = pic ? pic->GetSurface() : nullptr;
    if (!s || s->format->BytesPerPixel != 4) return;
    for (int y = 0; y < src.h; y++) {
        const int sy = src.y + y;
        if (sy < 0 || sy >= s->h) continue;
        const Uint32* row = reinterpret_cast<const Uint32*>(static_cast<const Uint8*>(s->pixels) + sy * s->pitch);
        for (int x = 0; x < src.w; x++) {
            const int sx = src.x + x;
            if (sx < 0 || sx >= s->w) continue;
            SDL_Color c;
            SDL_GetRGBA(row[sx], s->format, &c.r, &c.g, &c.b, &c.a);
            if (c.a > 0) PutPixel(pixels, dstX + x, dstY + y, c);
        }
    }
}

void Racing::DosSpan(int x0, int x1, int y, int colour, const SDL_Rect& clip) {
    if (y < clip.y || y >= clip.y + clip.h || colour < 0 || colour > 15) return;
    const SrLibColor& c = DOS_PALETTE[colour];
    const SDL_Color col = {c.r, c.g, c.b, 255};
    for (int x = std::max(x0, clip.x); x <= std::min(x1, clip.x + clip.w - 1); x++) PutPixel(pixels, x, y, col);
}

// Anchored at its base; side -1 mirrors it about x.
void Racing::DrawDosShape(int type, int x, int y, int size, int side, const SDL_Rect& clip) {
    if (type < 0 || type >= static_cast<int>(dosShapes.size())) return;
    if (size < 0 || size >= static_cast<int>(dosShapes[type].size())) return;
    for (const DosShapeLine& h : dosShapes[type][size]) {
        if (side == -1) {
            const int xr = x - h.dx;
            DosSpan(xr - h.w, xr, y + h.dy, h.colour, clip);
        } else {
            const int xl = x + h.dx;
            DosSpan(xl, xl + h.w, y + h.dy, h.colour, clip);
        }
    }
}

// Depth picks the size; the base row is at most 0x65.
void Racing::DrawDosScenery(int type, int x, int y, int depth, int side, const SDL_Rect& clip) {
    DrawDosShape(type, x, std::min(y, 0x65 - kViewOffsetY), SizeForDepth(depth, 6), side, clip);
}

// Align 1 ends at x, 0 is centred on (x, y), -1 starts at x. SR2 sheets are LIB3 ids.
void Racing::DrawDosSignPicture(int sheet, int x, int y, int depth, int align, const SDL_Rect& clip) {
    Bitmap* pic = sheet >= 2000 ? DosSr2Picture(sheet) : state.GetAssets().GetDosLib2Sprite(sheet);
    if (!pic) return;
    const int* s = kSignSize[SizeForDepth(depth, 6)];
    SDL_Rect src = {s[0], 0, s[1], s[2]};
    SDL_Rect dst = {align == 1 ? x - src.w : align == 0 ? x - src.w / 2 : x, align == 0 ? y - src.h / 2 : y - src.h,
                    src.w, src.h};
    SDL_Rect visible;
    if (!SDL_IntersectRect(&dst, &clip, &visible)) return;
    src = {src.x + visible.x - dst.x, src.y + visible.y - dst.y, visible.w, visible.h};
    DosBlit(pic, src, visible.x, visible.y);
}

// `posts` columns each side and a cross bar, the sign hung from the middle.
void Racing::DrawDosBanner(int xl, int xr, int ytop, int ybot, int depth, int posts, uint16_t flags, bool city,
                           const SDL_Rect& clip) {
    for (int si = posts; si != 0; si--) {
        for (int y = std::max(ytop, clip.y); y <= std::min(ybot, clip.y + clip.h - 1); y++) {
            DosSpan(xl - si, xl - si, y, 0x0A, clip);
            DosSpan(xr + si, xr + si, y, 0x0A, clip);
        }
        DosSpan(xl, xr, ytop + si - 1, 0x0A, clip);
    }
    const int mid = (xl + xr) >> 1;
    // SR2: the location sheet and the billboards.
    const bool sr2 = dosSignSheet >= 2000;
    if (flags & 0x1000) {
        DrawDosScenery(0x0D, mid, ytop, depth, 1, clip);   // CITY LIMITS
    } else if (flags & 0x2000) {
        DrawDosSignPicture(sr2 ? dosSignSheet : 258, mid, ytop, depth, 0, clip);
    } else if (city) {
        DrawDosSignPicture(sr2 ? ((flags & 0x4000) ? 2049 : 2050) : ((flags & 0x4000) ? 261 : 262), mid, ytop, depth,
                           0, clip);
    } else {
        DrawDosScenery((flags & 0x4000) ? 0x0C : 0x0E, mid, ytop, depth, 1, clip);   // route arrows
    }
}

// One mirror row: the banner, then rows 1..5 the front list at depth row + 5, without the town sign pictures.
// Screen coordinates, as the mirror table has them.
void Racing::DrawDosMirrorRow(int k, int xl, int xr, int xol, int xor_, int y, int archY, uint16_t L, uint16_t R,
                              uint16_t C) {
    if (C & 4) return;
    // SR2 clips to the whole mirror.
    const SDL_Rect clip = SrLibDosSr2() ? SDL_Rect{0xF0, 0x16 - kViewOffsetY, 0x13F - 0xF0 + 1, 0x2A - 0x16 + 1}
                                              : SDL_Rect{0xF2, 0x16 - kViewOffsetY, 0x13D - 0xF2 + 1, 0x2A - 0x16 + 1};
    const bool cross = (C & 1) != 0;
    const int depth = k + 5;
    y -= kViewOffsetY;
    archY -= kViewOffsetY;
    if (C & 0xF000) DrawDosBanner(xl, xr, archY, y, depth, 1, C, cross, clip);
    if (k >= 6) return;
    auto shape = [&](int type, int x, int side) { DrawDosScenery(type, x, y, depth, side, clip); };
    if (L & 0x20) shape(0, cross ? xl : xol, -1);
    if (L & 0x100) shape(4, cross ? xl : ((L & 0x200) ? 2 * xol - xl : xol), -1);
    if (L & 0x800) shape(3, xl, 1);
    if (L & 0x1000) shape(6, xl, 1);
    if (cross) {
        if (L & 0x40) DrawDosShape(2, xl, y, SizeForDepth(depth, 7), 1, clip);
        if (R & 0x40) DrawDosShape(2, xr, y, SizeForDepth(depth, 7), -1, clip);
    } else {
        if (L & 1) shape(1, xl, 1);
        if (L & 4) shape(7, xl, -1);
        if (L & 8) shape(8, xl, -1);
        if (L & 0x40) shape(0x0A, xol - ((xl - xol) >> 1), -1);
        if (L & 0x80) shape(0x0B, xol, -1);
        if (R & 1) shape(1, xr, 1);
        if (R & 4) shape(7, xr, 1);
        if (R & 8) shape(8, xr, 1);
        if (R & 0x40) shape(0x0A, xor_, 1);
        if (R & 0x80) shape(0x0B, xor_ + ((xor_ - xr) >> 1), 1);
        if (C & 2) shape(9, xr, 1);
    }
    if (R & 0x20) shape(0, cross ? xr : xor_, 1);
    if (R & 0x100) shape(4, cross ? xr : ((R & 0x200) ? 2 * xor_ - xr : xor_), 1);
    if (R & 0x2000) shape(0x12, xr, 1);
    if (R & 0x4000) shape(0x13, xr, 1);
    if (R & 0x800) shape(3, xr, 1);
    if (R & 0x1000) shape(6, xr, -1);
    if (C & 0x100) shape(5, xr, 1);
    if (C & 0x200) shape(0x10, xr, 1);
    if (C & 0x400) shape(0x11, xr, 1);
    if (C & 0x800) shape(0x0F, xr, 1);
}

Bitmap* Racing::DosSr2Picture(int id) {
    auto it = dosSr2Pictures.find(id);
    if (it != dosSr2Pictures.end()) return it->second.get();
    auto pic = state.GetAssets().DecodeDosPicture(id, {}, 12, 3);
    Bitmap* raw = pic.get();
    dosSr2Pictures[id] = std::move(pic);
    return raw;
}

// DS:ADD6: 0 cruising, 1 drag, 2/4 Grudge Night, 8 Aqueduct, 0x10 Mulholland.
int Racing::DosSr2Mode() const {
    if (cruiseMode) return 0;
    switch (sim.Kind()) {
        case srrace::RaceKind::Drag: return 1;
        case srrace::RaceKind::Grudge: return 2;
        case srrace::RaceKind::Aqueduct: return 8;
        case srrace::RaceKind::Mulholland: return 0x10;
        default: return 0;
    }
}

// Five bushes, two of them a step farther and smaller (0dcb:51e0).
void Racing::DrawDosBushGroup(int x, int y, int depth, int side, const SDL_Rect& clip) {
    static constexpr int kT1[13][2] = {{13, 13}, {11, 8}, {9, 6}, {7, 5}, {4, 5}, {3, 3}, {2, 3},
                                       {2, 3}, {2, 3}, {2, 3}, {2, 3}, {2, 3}, {2, 3}};
    static constexpr int kT2[13][2] = {{15, 17}, {13, 15}, {10, 12}, {9, 10}, {7, 10}, {5, 10}, {5, 10},
                                       {2, 10}, {2, 10}, {2, 10}, {2, 10}, {2, 10}, {2, 10}};
    const int d = std::min(depth, 10), d2 = d + 2;
    if (d == 0) x += side * 100;
    if (d == 1) x += side * 40;
    if (d == 2) x += side * 10;
    const int W = kT2[d][1], H = kT2[d][0];
    DrawDosShape(8, x, y, SizeForDepth(d, 6), side, clip);
    DrawDosShape(7, x + W * side, y, SizeForDepth(d, 6), side, clip);
    DrawDosShape(8, x + (W + kT1[d][0]) * side, y, SizeForDepth(d, 6), side, clip);
    DrawDosShape(7, x + (W >> 1) * side, y - H, SizeForDepth(d2, 6), side, clip);
    DrawDosShape(8, x + ((W >> 1) + kT1[d2][1]) * side, y - H, SizeForDepth(d2, 6), side, clip);
}

// SR2's mirror row (road_draw_mirror 0dcb:5aee): the banner, then mirror_objects at depth (row >> 1) + 7.
// Screen coordinates. No hillsides are drawn, so the hill-top tests always pass.
void Racing::DrawDosSr2MirrorRow(int k, const DosMirrorRow& m, uint16_t L, uint16_t R, uint16_t C) {
    const bool cross = (C & 1) != 0;
    if (cross && (C & 4)) return;
    const SDL_Rect clip = {0xF0, 0x16 - kViewOffsetY, 0x13F - 0xF0 + 1, 0x2A - 0x16 + 1};
    const int mode = DosSr2Mode();
    const bool mul = mode == 0x10;
    const int Y = m.y - kViewOffsetY;
    const int XL = m.xl, XR = m.xr, XOL = m.xol, XOR = m.xor_;
    if ((C & 0xF000) && !(mode & 0x16)) DrawDosBanner(XL, XR, m.top - kViewOffsetY, Y, k + 5, 1, C, cross, clip);
    if (k >= 7) return;
    const int d = (k >> 1) + 7;
    auto shape = [&](int x, int side, int type) { DrawDosShape(type, x, Y, SizeForDepth(d, 6), side, clip); };
    const int t = mul ? 0x15 : 4, u = mul ? 0x16 : 0x0B;
    if (!mul && (L & 0x20)) shape(XL, -1, 0);
    if (L & 0x100) shape(cross ? XL : (L & 0x200) ? 2 * XOL - XL : XOL, -1, cross ? 4 : t);
    if (!(mode & 7) && (L & 0x800)) shape(XL, -1, 3);
    if (!(mode & 7) && (L & 0x1000)) shape(XL, 1, 6);
    if (!(mode & 6) && (L & 1)) shape(XL, 1, 1);
    if (!(mode & 6) && (R & 1)) shape(XR, -1, 1);
    if (L & 0x40) shape(XOL, -1, 0x0A);
    if (L & 0x80) shape(!cross && (L & 2) ? (XOL + clip.x) >> 1 : XOL, -1, u);
    if (R & 0x40) shape(XOR, 1, 0x0A);
    if (R & 0x80) shape(!cross && (R & 2) ? (m.xfr + clip.x + clip.w - 1) >> 1 : XOR, 1, u);
    if (mul && (L & 0x10)) DrawDosBushGroup(XL, Y, d, 1, clip);
    if (mul && (R & 0x10)) DrawDosBushGroup(XR, Y, d, -1, clip);
    if (!cross) {
        if (L & 4) shape(XL, -1, 7);
        if (L & 8) shape(XL, -1, 8);
        if (R & 4) shape(XR, 1, 7);
        if (R & 8) shape(XR, 1, 8);
    } else {
        if (L & 0x40) DrawDosShape(2, XL, Y, SizeForDepth(d, 7), -1, clip);
        if (R & 0x40) DrawDosShape(2, XR, Y, SizeForDepth(d, 7), 1, clip);
    }
    if (!cross && (C & 2) && !(mode & 6)) shape(XOR - ((XR - XL) >> 3), 1, 9);
    if (!mul && (R & 0x20)) shape(XR, 1, 0);
    if (R & 0x100) shape(cross ? XR : (R & 0x200) ? 2 * XOR - XR : XOR, 1, cross ? 4 : t);
    if (R & 0x2000) shape(XR, 1, 0x12);
    if (R & 0x4000) shape(XR, 1, 0x13);
    if (R & 0x800) shape(XR, 1, 3);
    if (R & 0x1000) shape(XR, -1, 6);
    if ((C & 4) && !(mode & 7)) {
        const int lane = track.lane[m.seg];
        shape(XL + ((lane * (XR - XL)) >> 4), lane < 9 ? -1 : 1, 7);
    }
    if (mul && (C & 0x1000)) {
        const int lane = track.lane[m.seg];
        shape(XL + ((lane * (XR - XL)) >> 4), lane < 9 ? -1 : 1, 0x14);
    }
    if (C & 0x100) shape(XR, 1, 5);
    if (C & 0x200) shape(XR, 1, 0x10);
    if (C & 0x400) shape(XR, 1, 0x11);
    if (C & 0x800) shape(XR, 1, 0x0F);
}

// SR2's front row objects in the original's order; shape types are SR2_SHP set ids.
void Racing::DrawDosSr2RoadsideRow(int k) {
    if (k < 1 || k >= 11) return;
    const RowProjection& r = rows[k];
    const uint16_t L = track.left[r.seg];
    const uint16_t R = track.right[r.seg];
    const uint16_t C = track.flags[r.seg];
    const int mode = DosSr2Mode();
    const bool mul = mode == 0x10;
    const bool cross = (C & 1) != 0;
    // A side street in town; on Mulholland 4 is a rock.
    if (!mul && cross && (C & 4)) return;
    const int XL = r.leftX, XR = r.rightX, XOL = r.shoulderLX, XOR = r.shoulderRX, Y = r.y;
    const int YE = r.y - 400 / std::max(1, r.distance);
    const SDL_Rect& clip = kDosViewClip;
    // The base row stops at 0x65 unless noclamp.
    auto shape = [&](int x, int depth, int side, int type, bool noclamp) {
        const int y = noclamp ? Y : std::min(Y, 0x65 - kViewOffsetY);
        DrawDosShape(type, x, y, SizeForDepth(depth, 6), side > 0 ? 1 : -1, clip);
    };
    auto bushes = [&](int x, int side) { DrawDosBushGroup(x, Y, k, side, clip); };

    if (!mul && (L & 0x20)) shape(XL, k, -1, 0, false);
    if (L & 0x100) {
        const int t = mul ? 0x15 : 4;
        if (cross) shape(XL, k, -1, 4, true);
        else if (L & 0x200) shape(2 * XOL - XL, k + 2, -1, t, true);
        else shape(XOL, k, -1, t, true);
    }
    if (!(mode & 7) && (L & 0x800)) shape(XL, k, 1, 3, false);
    if (!(mode & 7) && (L & 0x1000)) shape(XL, k, 1, 6, false);
    if (!(mode & 6) && (L & 1)) {
        if (cross) DrawDosSignPicture(dosSignSheet, XL, (YE + Y) >> 1, k, 1, clip);
        else shape(XL, k, 1, 1, true);
    }
    if (mul && (L & 0x10)) bushes(XL, 1);
    const int u = mul ? 0x16 : 0x0B;
    if (L & 0x40) shape(XOL, k, -1, 0x0A, false);
    if (L & 0x80) shape(XOL, k, -1, u, false);
    if (R & 0x40) shape(XOR, k, 1, 0x0A, false);
    if (R & 0x80) shape(XOR + ((XOR - XR) >> 1), k, 1, u, false);
    if (!cross) {
        if (L & 4) shape(XL - 2, k, -1, 7, true);
        if (L & 8) shape(XL - 2, k, -1, 8, true);
        if (R & 4) shape(XR + 2, k, 1, 7, true);
        if (R & 8) shape(XR + 2, k, 1, 8, true);
    } else {
        // Hydrants: eight sizes, no clamp.
        if (L & 0x40) DrawDosShape(2, XL, Y, SizeForDepth(k, 7), 1, clip);
        if (R & 0x40) DrawDosShape(2, XR, Y, SizeForDepth(k, 7), -1, clip);
    }
    if (!cross && (C & 2) && !(mode & 6)) shape(XOR - ((XR - XL) >> 3), k, 1, 9, false);
    if (!mul && (R & 0x20)) shape(XR, k, 1, 0, false);
    if (R & 0x100) {
        const int t = mul ? 0x15 : 4;
        if (cross) shape(XR, k, 1, 4, true);
        else if (R & 0x200) shape(2 * XOR - XR, k + 3, 1, t, true);
        else shape(XOR, k, 1, t, true);
    }
    if (R & 0x2000) shape(XR, k, 1, 0x12, false);
    if (R & 0x4000) shape(XR, k, 1, 0x13, false);
    if (R & 0x800) shape(XR, k, 1, 3, false);
    if (R & 0x1000) shape(XR, k, -1, 6, false);
    if (!(mode & 6) && (R & 1)) {
        if (cross) DrawDosSignPicture(dosSignSheet, XR, (YE + Y) >> 1, k, -1, clip);
        else shape(XR, k, -1, 1, true);
    }
    if (mul && (R & 0x10)) bushes(XR, -1);
    // Rocks (C & 4) and oil (C & 0x1000) in their lane.
    if (mul && (C & (srrace::HAZARD_ROCK_FLAG | srrace::HAZARD_OIL_FLAG))) {
        const int lane = track.lane[r.seg];
        const int s = lane < 9 ? -1 : 1;
        const int x = XL + ((lane * (XR - XL)) >> 4);
        if (C & srrace::HAZARD_ROCK_FLAG) shape(x, k, s, 7, true);
        if (C & srrace::HAZARD_OIL_FLAG) shape(x, k, s, 0x14, true);
    }
    if ((C & 0xF000) && !(mode & 0x16)) DrawDosBanner(XL, XR, r.archY, Y, k, kPostWidth[k] + 1, C, cross, clip);
    if (C & 0x100) shape(XR, k, 1, 5, false);
    if (C & 0x800) shape(XR, k, 1, 0x0F, false);
    if (C & 0x200) shape(XR, k, 1, 0x10, false);
    if (C & 0x400) shape(XR, k, 1, 0x11, false);
}

// The front row objects in the original's order. Rows 1..10 only.
void Racing::DrawDosRoadsideRow(int k) {
    if (k < 1 || k >= 11) return;
    const RowProjection& r = rows[k];
    const uint16_t L = track.left[r.seg];
    const uint16_t R = track.right[r.seg];
    const uint16_t C = track.flags[r.seg];
    if (C & 4) return;
    const bool cross = (C & 1) != 0;
    const int XL = r.leftX, XR = r.rightX, XOL = r.shoulderLX, XOR = r.shoulderRX, Y = r.y;
    const int YE = r.y - 400 / std::max(1, r.distance);
    const SDL_Rect& clip = kDosViewClip;
    auto shape = [&](int type, int x, int side) { DrawDosScenery(type, x, Y, k, side, clip); };

    if (L & 0x20) shape(0, cross ? XL : XOL, -1);
    if (L & 0x100) shape(4, cross ? XL : ((L & 0x200) ? 2 * XOL - XL : XOL), -1);
    if (L & 0x800) shape(3, XL, 1);
    if (L & 0x1000) shape(6, XL, 1);
    if (L & 1) {
        if (cross) DrawDosSignPicture(dosSignSheet, XL, (YE + Y) >> 1, k, 1, clip);
        else shape(1, XL, 1);
    }
    if (cross) {
        // Hydrants: up to 8 sizes, no row clamp.
        if (L & 0x40) DrawDosShape(2, XL, Y, SizeForDepth(k, 7), 1, clip);
        if (R & 0x40) DrawDosShape(2, XR, Y, SizeForDepth(k, 7), -1, clip);
    } else {
        if (L & 4) shape(7, XL, -1);
        if (L & 8) shape(8, XL, -1);
        if (L & 0x40) shape(0x0A, XOL - ((XL - XOL) >> 1), -1);
        if (L & 0x80) shape(0x0B, XOL, -1);
        if (R & 4) shape(7, XR, 1);
        if (R & 8) shape(8, XR, 1);
        if (R & 0x40) shape(0x0A, XOR, 1);
        if (R & 0x80) shape(0x0B, XOR + ((XOR - XR) >> 1), 1);
        if (C & 2) shape(9, XR, 1);
    }
    if (R & 0x20) shape(0, cross ? XR : XOR, 1);
    if (R & 0x100) shape(4, cross ? XR : ((R & 0x200) ? 2 * XOR - XR : XOR), 1);
    if (R & 0x2000) shape(0x12, XR, 1);
    if (R & 0x4000) shape(0x13, XR, 1);
    if (R & 0x800) shape(3, XR, 1);
    if (R & 0x1000) shape(6, XR, -1);
    if (R & 1) {
        if (cross) DrawDosSignPicture(dosSignSheet, XR, (YE + Y) >> 1, k, -1, clip);
        else shape(1, XR, 1);
    }
    if (C & 0xF000) DrawDosBanner(XL, XR, r.archY, Y, k, kPostWidth[k] + 1, C, cross, clip);
    if (C & 0x100) shape(5, XR, 1);
    if (C & 0x800) shape(0x0F, XR, 1);
    if (C & 0x200) shape(0x10, XR, 1);
    if (C & 0x400) shape(0x11, XR, 1);
}

namespace {

// Row and column i stay when bit 0x80 >> (i & 7) of the mask is set.
std::unique_ptr<Bitmap> ShrinkDos(Bitmap* src, uint8_t mask) {
    if (!src || !src->GetSurface()) return nullptr;
    SDL_Surface* s = src->GetSurface();
    auto keep = [mask](int i) { return (mask >> (7 - (i & 7))) & 1; };
    std::vector<int> cols, rowsKept;
    for (int x = 0; x < s->w; x++) if (keep(x)) cols.push_back(x);
    for (int y = 0; y < s->h; y++) if (keep(y)) rowsKept.push_back(y);
    if (cols.empty() || rowsKept.empty()) return nullptr;
    auto out = std::make_unique<Bitmap>(static_cast<int>(cols.size()), static_cast<int>(rowsKept.size()), 32);
    SDL_Surface* d = out->GetSurface();
    SDL_LockSurface(s);
    SDL_LockSurface(d);
    for (size_t y = 0; y < rowsKept.size(); y++) {
        const Uint32* from = reinterpret_cast<const Uint32*>(static_cast<const Uint8*>(s->pixels) + rowsKept[y] * s->pitch);
        Uint32* to = reinterpret_cast<Uint32*>(static_cast<Uint8*>(d->pixels) + y * d->pitch);
        for (size_t x = 0; x < cols.size(); x++) {
            Uint8 r, g, b, a;
            SDL_GetRGBA(from[cols[x]], s->format, &r, &g, &b, &a);
            to[x] = SDL_MapRGBA(d->format, r, g, b, a);
        }
    }
    SDL_UnlockSurface(d);
    SDL_UnlockSurface(s);
    out->UpdateFromSurface();
    out->SetDimensions(d->w, d->h);
    out->SetVisible(true);
    return out;
}

// {side, rear 3/4, rear, front} per class.
constexpr int kDosOppPics[5][4] = {{3, 4, 57, 91}, {10, 12, 11, 239}, {10, 247, 248, 92},
                                   {10, 249, 250, 251}, {10, 253, 252, 254}};

}

// The opponent's paint goes on entries 12 (dark) and 3 (light); the police take the grey and white pair.
void Racing::LoadDosOpponentSprites(bool sr1Lib) {
    AssetManager& assets = state.GetAssets();
    const std::vector<uint16_t> paint = GetStandardCarColor(static_cast<StandardCarColor>(opponentColor));
    auto pic = [&](int index, const std::vector<uint16_t>& ramp) {
        return assets.DecodeDosPicture(HOT_DATA_SPRITE_BASE + index, ramp, 12, 3, sr1Lib);
    };
    auto shrinkSet = [](std::unique_ptr<Bitmap>* set, int from, const uint8_t (&masks)[3], int to) {
        for (int k = 0; k < 3; k++) set[to + k] = ShrinkDos(set[from].get(), masks[k]);
    };
    const int* p = kDosOppPics[std::clamp(dosOppClass, 0, 4)];
    dosOpp[0] = pic(p[0], paint);
    dosOpp[1] = pic(p[1], paint);
    dosOpp[2] = pic(p[2], paint);
    shrinkSet(dosOpp, 2, {0x57, 0x25, 0x22}, 3);
    shrinkSet(dosOpp, 5, {0xF7, 0x75, 0x52}, 6);
    dosOpp[9] = pic(p[3], paint);
    shrinkSet(dosOpp, 9, {0x75, 0x54, 0x21}, 10);
    if (sr1Lib) return;

    std::vector<uint16_t> police(9, 0);
    police[DOS_CAR_RAMP_DARK] = 0x0AAA;
    police[DOS_CAR_RAMP_LIGHT] = 0x0FFF;
    dosCop[0] = pic(p[0], police);
    dosCop[1] = pic(241, police);
    std::unique_ptr<Bitmap> rear = pic(242, police);
    dosCop[2] = ShrinkDos(rear.get(), 0x57);
    for (int k = 3; k <= 8; k++) dosCop[k] = ShrinkDos(rear.get(), 0x57);
    dosCop[9] = pic(246, police);
    shrinkSet(dosCop, 9, {0x75, 0x54, 0x21}, 10);
}

// SR2: the class's row of SR2_DATA block 8 with block 7's shrink masks; the police are row 5 with the opponent's
// side.
void Racing::LoadDosSr2OpponentSprites() {
    AssetManager& assets = state.GetAssets();
    const std::vector<uint8_t>& data = assets.GetDosHotData();
    constexpr size_t kBlock7 = 0x73A, kBlock8 = 0x8C6;
    if (data.size() < kBlock8 + 6 * 14) return;
    auto word = [&](size_t at) { return data[at] | (data[at + 1] << 8); };
    auto mask = [&](int record, int byte) { return data[kBlock7 + 22 * record + byte]; };
    const std::vector<uint16_t> paint = GetStandardCarColor(static_cast<StandardCarColor>(opponentColor));
    auto pic = [&](int id, const std::vector<uint16_t>& ramp) { return assets.DecodeDosPicture(id, ramp, 12, 3); };
    auto shrinkSet = [](std::unique_ptr<Bitmap>* set, int from, const uint8_t (&masks)[3], int to) {
        for (int k = 0; k < 3; k++) set[to + k] = ShrinkDos(set[from].get(), masks[k]);
    };
    const int cls = std::clamp(sr2OppStyle, 0, 4);
    const size_t row = kBlock8 + 14 * cls;
    dosOpp[0] = pic(word(row), paint);
    dosOpp[1] = pic(word(row + 2), paint);
    dosOpp[2] = pic(word(row + 4), paint);
    shrinkSet(dosOpp, 2, {mask(3 * cls, 9), mask(3 * cls, 10), mask(3 * cls, 11)}, 3);
    shrinkSet(dosOpp, 5, {mask(3 * cls + 1, 9), mask(3 * cls + 1, 10), mask(3 * cls + 1, 11)}, 6);
    dosOpp[9] = pic(word(row + 10), paint);
    shrinkSet(dosOpp, 9, {mask(3 * cls + 2, 9), mask(3 * cls + 2, 10), mask(3 * cls + 2, 11)}, 10);

    std::vector<uint16_t> police(9, 0);
    police[DOS_CAR_RAMP_DARK] = 0x0AAA;
    police[DOS_CAR_RAMP_LIGHT] = 0x0FFF;
    const size_t cop = kBlock8 + 14 * 5;
    dosCop[0] = pic(word(row), police);
    dosCop[1] = pic(word(cop + 2), police);
    std::unique_ptr<Bitmap> rear = pic(word(cop + 4), police);
    for (int k = 2; k <= 8; k++) dosCop[k] = ShrinkDos(rear.get(), mask(15, 0));
    dosCop[9] = pic(word(cop + 10), police);
    shrinkSet(dosCop, 9, {mask(17, 0), mask(17, 1), mask(17, 2)}, 10);
}

// The sky and the range scroll with the heading in 8-pixel steps, the ground fills up to row 100. A race uses the
// horizon of the car's height; a town cruise a fixed sky, range and rooftops.
void Racing::RenderDosSky() {
    AssetManager& assets = state.GetAssets();
    Bitmap* sky = assets.GetDosLib2Sprite(5);
    Bitmap* hills = assets.GetDosLib2Sprite(267);
    if (!sky || !hills) return;
    const int heading = viewPlayer.heading;
    auto scroll = [heading](int shift, int& a, int& b) {
        const int m = (static_cast<uint16_t>(std::abs(heading) << shift) % 0x140) & ~7;
        if (heading > 0) { a = m; b = 0x140 - m; } else { b = m; a = 0x140 - m; }
    };
    // Screen rows, clipped to the view.
    auto blit = [&](Bitmap* pic, int sx, int sy, int w, int h, int dx, int dy) {
        const int top = std::max(dy, 0x12), bottom = std::min(dy + h, 0x65);
        if (w <= 0 || bottom <= top) return;
        SDL_Rect src = {sx, sy + top - dy, w, bottom - top};
        DosBlit(pic, src, dx, top - kViewOffsetY);
    };
    auto fill = [&](int from, int colour) {
        for (int y = from; y < 0x65; y++) DosSpan(0, GAME_WIDTH - 1, y - kViewOffsetY, colour, {0, 0, GAME_WIDTH, GAME_RACING_HEIGHT});
    };
    int a = 0, b = 0;
    if (cruiseMode) {
        blit(sky, 0, 0, 0x140, 0x1D, 0, 0x12);
        blit(hills, 0, 0, 0x140, 0x10, 0, 0x2F);
        if (Bitmap* roofs = assets.GetDosLib2Sprite(8)) {
            const SDL_Rect n = roofs->GetNaturalSize();
            DosBlit(roofs, {0, 0, n.w, n.h}, 0x2C, 0x2F + 0x0C - kViewOffsetY);
        }
        fill(0x3F, 1);
        return;
    }
    const int hy = ((0x7D0 + 0xF0 * viewPlayer.elevAtCar - 0x76C) * 4) / 0xF0 + 0x3C;
    const int h = hy - 0x1E;
    scroll(1, a, b);
    blit(sky, 0, 0x34 - h, b, h, a, 0x12);
    blit(sky, b, 0x34 - h, a, h, 0, 0x12);
    scroll(2, a, b);
    blit(hills, 0, 0, b, 0x14, a, hy - 0x0C);
    blit(hills, b, 0, a, 0x14, 0, hy - 0x0C);
    int top = hy + 8;
    // Unclamped: a row out of sight is clamped to the view's top, which would put the ground over everything.
    for (int k = kForwardRows - 1; k >= 1; k--) top = std::min(top, rows[k].yRaw + kViewOffsetY);
    fill(top, 9);
}
