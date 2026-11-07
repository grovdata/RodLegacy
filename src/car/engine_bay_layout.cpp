#include "car/engine_bay_layout.h"

namespace {

// Parts composite into a 176x167 buffer at (38,4); tables are relative to 14px left of that.
constexpr int kOriginX = 24;

// Screws blit a fixed 13-row box, bottom-aligned on the table position.
constexpr int kScrewBoxH = 13;

// Every engine table is indexed by body shape, not by CarEngine_t.
int EngineTier(CarEngine_t engine) {
    switch (engine) {
        case CarEngineChrysler_V6:
        case CarEngineGM_V6:
        case CarEngineFord_V6:
            return 0;
        case CarEngineChrysler_V8_285:
        case CarEngineGM_V8_282:
        case CarEngineFord_V8_292:
            return 1;
        default:
            return 2;
    }
}

// DOS, relative to the bay picture. The engine entry is its top-left corner, the rest bottom-left; screws are
// the bolt's bottom with the sprite 2 px left of it.
constexpr SDL_Point kDosOrigin = {0x60, 9};
const SDL_Point kDosEngineTopLeft[3] = {{24, 68}, {24, 68}, {16, 68}};
const SDL_Point kDosEngineScrew[3] = {{109, 112}, {120, 111}, {124, 116}};
// Connector top-left per engine, connected then disconnected.
const SDL_Point kDosWire[3][2] = {{{75, 113}, {64, 122}}, {{83, 110}, {72, 119}}, {{83, 118}, {72, 127}}};
const SDL_Point kDosCarbSlot[10] = {
    {90, 70}, {98, 70}, {94, 70}, {64, 70}, {90, 70},
    {115, 70}, {72, 71}, {111, 71}, {71, 69}, {115, 69}
};
// Both bolts of each carburettor picture: 2-barrel, 4-barrel, racing 4-barrel.
const SDL_Point kDosCarbScrewOffset[2][3] = {{{10, -1}, {11, -1}, {11, -1}}, {{21, -1}, {29, -1}, {29, -1}}};
constexpr int kDosScrewBoxH = 15;

const SDL_Point kEngineBody[3] = {{24, 156}, {24, 156}, {14, 165}};
const SDL_Point kEngineScrew[3] = {{147, 129}, {166, 129}, {174, 134}};
const SDL_Point kEngineWire[3] = {{150, 160}, {168, 161}, {174, 169}};
const SDL_Point kManifoldBody = {56, 76};

// Carb position slots 4..13, and the first slot each manifold class draws into.
const SDL_Point kCarbSlot[10] = {
    {80, 56}, {87, 51}, {80, 51}, {56, 56}, {80, 56},
    {104, 56}, {64, 51}, {104, 51}, {64, 52}, {104, 52}
};
const int kClassFirstSlot[5] = {5, 6, 7, 10, 12};

// Added to the carb's own slot position to get its screw.
const SDL_Point kCarbScrewOffset[3] = {{18, -4}, {30, -2}, {30, -2}};

// A class with more than one carb uses consecutive slots.
SDL_Point CarbSlot(ManifoldType manifold, CarEngine_t engine, int carbIndex) {
    int cls = ManifoldClass(manifold);
    int slot = kClassFirstSlot[cls < 5 ? cls : 4];   // SR2's extra manifolds have no bay art yet
    // The single-carb 2-barrel manifold sits lower on a V6 block.
    if (cls == 0 && EngineTier(engine) == 0) slot = 4;
    slot += carbIndex;
    if (slot < 4) slot = 4;
    if (slot > 13) slot = 13;
    return SrLibDosSr1() ? kDosCarbSlot[slot - 4] : kCarbSlot[slot - 4];
}

SDL_Rect BottomAnchoredRect(SDL_Rect asset, SDL_Point table) {
    if (SrLibDosSr1()) return {table.x + kDosOrigin.x, table.y + kDosOrigin.y - asset.h, asset.w, asset.h};
    return {table.x + kOriginX, table.y - asset.h, asset.w, asset.h};
}

}

SDL_Rect EngineBodyRect(SDL_Rect asset, CarEngine_t engine) {
    if (SrLibDosSr1()) {
        const SDL_Point& t = kDosEngineTopLeft[EngineTier(engine)];
        return {t.x + kDosOrigin.x, t.y + kDosOrigin.y, asset.w, asset.h};
    }
    return BottomAnchoredRect(asset, kEngineBody[EngineTier(engine)]);
}

SDL_Rect ManifoldBodyRect(SDL_Rect asset, ManifoldType manifold) {
    (void)manifold;  // one position for every manifold body
    return BottomAnchoredRect(asset, kManifoldBody);
}

// Reads the engine the car carries, not whether it is bolted in: a bay with the engine out reverts to the wide body.
bool ManifoldBodyIsNarrow(ManifoldType manifold, CarEngine_t engine) {
    const int cls = ManifoldClass(manifold);
    return cls == 2 || (cls == 0 && EngineTier(engine) == 0);
}

SDL_Rect CarbBodyRect(SDL_Rect asset, ManifoldType manifold, CarEngine_t engine, int carbIndex) {
    return BottomAnchoredRect(asset, CarbSlot(manifold, engine, carbIndex));
}

// The wire is not bottom-anchored: its entry is an offset marker, art at (x-12, y-22).
SDL_Rect EngineWireRect(SDL_Rect asset, CarEngine_t engine) {
    if (SrLibDosSr1()) {
        // The connected connector (LIB2 95) is 18 tall, the loose one (94) 11.
        const SDL_Point& t = kDosWire[EngineTier(engine)][asset.h > 11 ? 0 : 1];
        return {t.x + kDosOrigin.x, t.y + kDosOrigin.y, asset.w, asset.h};
    }
    const SDL_Point& t = kEngineWire[EngineTier(engine)];
    return {t.x - 12, t.y - 22, asset.w, asset.h};
}

int EngineBayFirstScrew(int partSlot) {
    return partSlot == 0 ? 0 : (partSlot == 1 ? 1 : 1 + partSlot);
}

int EngineBayScrewCount(int partSlot) {
    return partSlot == 1 || (partSlot > 1 && SrLibDosSr1()) ? 2 : 1;
}

// The manifold's are 1 and 2; a DOS carb's second is three on from its first.
int EngineBayScrew(int partSlot, int n) {
    return EngineBayFirstScrew(partSlot) + (partSlot > 1 ? 3 * n : n);
}

int EngineBayScrewPart(int screwIndex) {
    const int carb = EngineBayScrewCarb(screwIndex);
    return carb >= 0 ? 2 + carb : screwIndex == 0 ? 0 : 1;
}

bool EngineBayScrewExists(int screwIndex) {
    const int part = EngineBayScrewPart(screwIndex);
    for (int n = 0; n < EngineBayScrewCount(part); n++) {
        if (EngineBayScrew(part, n) == screwIndex) return true;
    }
    return false;
}

SDL_Point EngineBayScrewAnchor(int screwIndex, CarEngine_t engine, ManifoldType manifold,
                               CarburetorType carb) {
    if (SrLibDosSr1()) {
        SDL_Point t;
        if (screwIndex == 0) {
            t = kDosEngineScrew[EngineTier(engine)];
        } else if (screwIndex <= 2) {
            t = {screwIndex == 1 ? 68 : (ManifoldBodyIsNarrow(manifold, engine) ? 144 : 160), 74};
        } else {
            const SDL_Point slot = CarbSlot(manifold, engine, EngineBayScrewCarb(screwIndex));
            int carbType = (int)carb;
            if (carbType < 0 || carbType > (int)CARB_4BARREL_RACING) carbType = 0;
            const SDL_Point off = kDosCarbScrewOffset[screwIndex >= 6][carbType];
            t = {slot.x + off.x, slot.y + off.y};
        }
        return {t.x - 2 + kDosOrigin.x, t.y + kDosOrigin.y};
    }
    if (screwIndex >= 6) return {-100, -100};
    SDL_Point t;
    switch (screwIndex) {
        case 0:
            t = kEngineScrew[EngineTier(engine)];
            break;
        case 1:
            t = {74, 75};
            break;
        case 2:
            // An 88px-wide body pulls its right screw in.
            t = {ManifoldBodyIsNarrow(manifold, engine) ? 131 : 153, 75};
            break;
        default: {
            SDL_Point slot = CarbSlot(manifold, engine, screwIndex - 3);
            int carbType = (int)carb;
            if (carbType < 0 || carbType > (int)CARB_4BARREL_RACING) carbType = 0;
            const SDL_Point& off = kCarbScrewOffset[carbType];
            t = {slot.x + off.x, slot.y + off.y};
            break;
        }
    }
    return {t.x + kOriginX, t.y};
}

// Widened to cover the sprite so a click on the visible screw always lands.
SDL_Rect EngineBayScrewZone(SDL_Point anchor) {
    // DOS: 6 wide, from 13 above the bolt's bottom to 2 below it.
    if (SrLibDosSr1()) return {anchor.x, anchor.y + 2 - kDosScrewBoxH, 6, 16};
    return {anchor.x - 2, anchor.y - kScrewBoxH, 10, 16};
}

SDL_Rect EngineBayBounds() {
    return SrLibDosSr1() ? SDL_Rect{kDosOrigin.x, kDosOrigin.y, 200, 143} : SDL_Rect{24, 0, 200, 189};
}

// DOS slides parts and bolts between rows 0x0D and 0x93.
SDL_Rect EngineBayMask() {
    return SrLibDosSr1() ? SDL_Rect{kDosOrigin.x, 0x0D, 200, 0x93 - 0x0D} : SDL_Rect{28, 4, 193, 181};
}

AmigaLibAsset EngineBodyAsset(CarEngine_t type) {
    switch (EngineTier(type)) {
        case 0: return ENGINE_V6;
        case 1: return ENGINE_V8;
        default: return ENGINE_V8_BIG;
    }
}

// MANIFOLD5 is the narrow 2-barrel body, substituted for MANIFOLD4 on a V6.
AmigaLibAsset ManifoldBodyAsset(ManifoldType type, CarEngine_t engine) {
    switch (type) {
        case MANIFOLD_2BARREL:
            return ManifoldBodyIsNarrow(type, engine) ? ENGINE_MANIFOLD5 : ENGINE_MANIFOLD4;
        case MANIFOLD_4BARREL: return ENGINE_MANIFOLD3;
        case MANIFOLD_DUAL_QUAD: return ENGINE_MANIFOLD2;
        case MANIFOLD_TRIPLE_2BARREL: return ENGINE_MANIFOLD6;
        case MANIFOLD_RACING:
        case MANIFOLD_TUNNEL_RAM:
        case MANIFOLD_DUAL_TUNNEL_RAM:
        case MANIFOLD_FUEL_INJECTION:
        case MANIFOLD_SUPERCHARGER: return ENGINE_MANIFOLD1;   // SR2's extra manifolds: placeholder art
    }
    return ENGINE_MANIFOLD4;
}

AmigaLibAsset CarbBodyAsset(CarburetorType type) {
    switch (type) {
        case CARB_2BARREL: return ENGINE_CARB_2BARREL;
        case CARB_4BARREL: return ENGINE_CARB_4BARREL;
        case CARB_4BARREL_RACING: return ENGINE_CARB_4BARREL_RACING;
    }
    return ENGINE_CARB_2BARREL;
}

BayLayout ComputeBayLayout(const BayParts& p, const BayArtSize& size) {
    BayLayout l{};
    const AmigaLibAsset engine = EngineBodyAsset(p.engine);
    l.parts[0] = {engine, EngineBodyRect(size(engine), p.engine)};
    const AmigaLibAsset manifold = ManifoldBodyAsset(p.manifold, p.engine);
    l.parts[1] = {manifold, ManifoldBodyRect(size(manifold), p.manifold)};
    for (int i = 0; i < kMaxCarburetors; i++) {
        const AmigaLibAsset carb = CarbBodyAsset(p.carbs[i]);
        l.parts[2 + i] = {carb, CarbBodyRect(size(carb), p.manifold, p.engine, i)};
    }
    const AmigaLibAsset wires[2] = {ENGINE_WIRE_ATTACHED, ENGINE_WIRE_DETACHED};
    for (int k = 0; k < 2; k++) l.wire[k] = {wires[k], EngineWireRect(size(wires[k]), p.engine)};
    for (int i = 0; i < kEngineBayScrewCount; i++) {
        const int mount = EngineBayScrewCarb(i);
        l.screws[i] = EngineBayScrewAnchor(i, p.engine, p.manifold, p.carbs[mount < 0 ? 0 : mount]);
    }
    return l;
}
