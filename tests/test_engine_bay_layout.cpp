#include <doctest/doctest.h>
#include "car/engine_bay_layout.h"
#include "parsers/libp.h"

namespace {

const SDL_Rect kV6 = {0, 0, 136, 112};
const SDL_Rect kV8 = {0, 0, 152, 112};
const SDL_Rect kV8Big = {0, 0, 176, 125};
const SDL_Rect kWire = {0, 0, 40, 23};
const SDL_Rect kCarb2Brl = {0, 0, 32, 29};
const SDL_Rect kCarb4Brl = {0, 0, 40, 38};
const SDL_Rect kCarbRacing = {0, 0, 40, 47};
const SDL_Rect kManifoldWide = {0, 0, 112, 34};

bool Same(SDL_Rect a, SDL_Rect b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

}

TEST_SUITE("Engine bay layout") {

TEST_CASE("engine bodies sit where the binary's table puts them") {
    CHECK(Same(EngineBodyRect(kV6, CarEngineGM_V6), {48, 44, 136, 112}));
    CHECK(Same(EngineBodyRect(kV8, CarEngineFord_V8_292), {48, 44, 152, 112}));
    CHECK(Same(EngineBodyRect(kV8Big, CarEngineChrysler_V8_340), {38, 40, 176, 125}));
}

TEST_CASE("engine ground wire tracks the block") {
    CHECK(Same(EngineWireRect(kWire, CarEngineGM_V6), {138, 138, 40, 23}));
    CHECK(Same(EngineWireRect(kWire, CarEngineGM_V8_282), {156, 139, 40, 23}));
    CHECK(Same(EngineWireRect(kWire, CarEngineGM_V8_327), {162, 147, 40, 23}));
}

TEST_CASE("manifold body has one position for every class") {
    CHECK(Same(ManifoldBodyRect(kManifoldWide, MANIFOLD_2BARREL), {80, 42, 112, 34}));
    CHECK(Same(ManifoldBodyRect(kManifoldWide, MANIFOLD_RACING), {80, 42, 112, 34}));
}

TEST_CASE("the 2-barrel manifold has a narrow body for the V6 block") {
    // A V6 takes only the two 2-barrel manifolds, and both draw 88px wide.
    CHECK(ManifoldBodyIsNarrow(MANIFOLD_2BARREL, CarEngineGM_V6) == true);
    CHECK(ManifoldBodyIsNarrow(MANIFOLD_TRIPLE_2BARREL, CarEngineGM_V6) == true);
    // On a V8 the same part is the 112px body.
    CHECK(ManifoldBodyIsNarrow(MANIFOLD_2BARREL, CarEngineGM_V8_282) == false);
    CHECK(ManifoldBodyIsNarrow(MANIFOLD_2BARREL, CarEngineFord_V8_351) == false);
    CHECK(ManifoldBodyIsNarrow(MANIFOLD_4BARREL, CarEngineGM_V6) == false);
    CHECK(ManifoldBodyIsNarrow(MANIFOLD_RACING, CarEngineGM_V6) == false);
    CHECK(ManifoldBodyIsNarrow(MANIFOLD_TRIPLE_2BARREL, CarEngineGM_V8_327) == true);
}

TEST_CASE("manifold class decides how many carburetors it mounts") {
    CHECK(CarburetorsPerManifold(MANIFOLD_2BARREL) == 1);
    CHECK(CarburetorsPerManifold(MANIFOLD_4BARREL) == 1);
    CHECK(CarburetorsPerManifold(MANIFOLD_TRIPLE_2BARREL) == 3);
    CHECK(CarburetorsPerManifold(MANIFOLD_DUAL_QUAD) == 2);
    CHECK(CarburetorsPerManifold(MANIFOLD_RACING) == 2);
}

TEST_CASE("carb position is decided by the manifold under it") {
    // Single-carb 2-barrel manifold sits lower on a V6 than on a V8.
    CHECK(Same(CarbBodyRect(kCarb2Brl, MANIFOLD_2BARREL, CarEngineGM_V6, 0), {104, 27, 32, 29}));
    CHECK(Same(CarbBodyRect(kCarb2Brl, MANIFOLD_2BARREL, CarEngineGM_V8_327, 0), {111, 22, 32, 29}));
    CHECK(Same(CarbBodyRect(kCarb4Brl, MANIFOLD_4BARREL, CarEngineGM_V6, 0), {104, 13, 40, 38}));
    CHECK(Same(CarbBodyRect(kCarbRacing, MANIFOLD_RACING, CarEngineGM_V8_327, 0), {88, 5, 40, 47}));
    CHECK(Same(CarbBodyRect(kCarbRacing, MANIFOLD_RACING, CarEngineGM_V8_327, 1), {128, 5, 40, 47}));
}

TEST_CASE("multi-carb manifolds space their mounts evenly") {
    // Triple 2-barrel: three carbs, 24px apart, all on one row.
    for (int i = 0; i < 3; i++) {
        SDL_Rect r = CarbBodyRect(kCarb2Brl, MANIFOLD_TRIPLE_2BARREL, CarEngineGM_V6, i);
        CHECK(Same(r, {80 + i * 24, 27, 32, 29}));
    }
    // Dual quad: two 4-barrels, 40px apart.
    CHECK(Same(CarbBodyRect(kCarb4Brl, MANIFOLD_DUAL_QUAD, CarEngineGM_V6, 0), {88, 13, 40, 38}));
    CHECK(Same(CarbBodyRect(kCarb4Brl, MANIFOLD_DUAL_QUAD, CarEngineGM_V6, 1), {128, 13, 40, 38}));
}

TEST_CASE("screws mount on the part they hold") {
    SDL_Point engineScrew = EngineBayScrewAnchor(0, CarEngineGM_V6, MANIFOLD_2BARREL, CARB_2BARREL);
    CHECK(engineScrew.x == 171);
    CHECK(engineScrew.y == 129);

    // Both manifold screws share a row; the narrow triple body pulls the
    // right-hand one in.
    CHECK(EngineBayScrewAnchor(1, CarEngineGM_V6, MANIFOLD_4BARREL, CARB_4BARREL).x == 98);
    CHECK(EngineBayScrewAnchor(2, CarEngineGM_V6, MANIFOLD_4BARREL, CARB_4BARREL).x == 177);
    CHECK(EngineBayScrewAnchor(2, CarEngineGM_V6, MANIFOLD_TRIPLE_2BARREL, CARB_2BARREL).x == 155);
    // Same for the 2-barrel's narrow V6 body, which the V8 keeps wide.
    CHECK(EngineBayScrewAnchor(2, CarEngineGM_V6, MANIFOLD_2BARREL, CARB_2BARREL).x == 155);
    CHECK(EngineBayScrewAnchor(2, CarEngineGM_V8_282, MANIFOLD_2BARREL, CARB_2BARREL).x == 177);

    SDL_Point carbScrew =
        EngineBayScrewAnchor(3, CarEngineGM_V8_327, MANIFOLD_RACING, CARB_4BARREL_RACING);
    CHECK(carbScrew.x == 118);
    CHECK(carbScrew.y == 50);
    // The second carb's screw follows its own mount.
    SDL_Point carbScrew2 =
        EngineBayScrewAnchor(4, CarEngineGM_V8_327, MANIFOLD_RACING, CARB_4BARREL_RACING);
    CHECK(carbScrew2.x == 158);
    CHECK(carbScrew2.y == 50);
}

TEST_CASE("screw hotspot covers the sprite") {
    SDL_Point anchor = {118, 50};
    SDL_Rect zone = EngineBayScrewZone(anchor);
    CHECK(zone.x <= anchor.x);
    CHECK(zone.x + zone.w >= anchor.x + 8);
    CHECK(zone.y <= anchor.y - 13);
    CHECK(zone.y + zone.h >= anchor.y);
}

}

TEST_CASE("DOS carburettors have a pair of bolts") {
    SrLibSetDosArt(SrDosArt::Sr1);
    const SDL_Point a = EngineBayScrewAnchor(3, CarEngineGM_V8_327, MANIFOLD_4BARREL, CARB_4BARREL);
    const SDL_Point b = EngineBayScrewAnchor(6, CarEngineGM_V8_327, MANIFOLD_4BARREL, CARB_4BARREL);
    CHECK(b.x - a.x == 18);
    CHECK(b.y == a.y);
    const SDL_Point c = EngineBayScrewAnchor(3, CarEngineGM_V6, MANIFOLD_2BARREL, CARB_2BARREL);
    const SDL_Point d = EngineBayScrewAnchor(6, CarEngineGM_V6, MANIFOLD_2BARREL, CARB_2BARREL);
    CHECK(d.x - c.x == 11);
    CHECK(EngineBayScrewCarb(8) == 2);
    CHECK(EngineBayScrewCarb(2) == -1);
    SrLibSetDosArt(SrDosArt::Off);
}

// SR1 DOS, every engine / manifold / carb against the original's tables (garage_bay.c, docs/dos_gfx/sr1.md):
// bay origin (0x60, 9), table points bottom-left, bolts drawn 2 px left of theirs.
TEST_SUITE("Engine bay layout, SR1 DOS") {

namespace {

constexpr int kOx = 0x60, kOy = 9;

struct DosArt {
    DosArt() { SrLibSetDosArt(SrDosArt::Sr1); }
    ~DosArt() { SrLibSetDosArt(SrDosArt::Off); }
};

const CarEngine_t kEngines[] = {CarEngineChrysler_V6, CarEngineChrysler_V8_285, CarEngineChrysler_V8_340,
                                CarEngineGM_V6, CarEngineGM_V8_282, CarEngineGM_V8_327,
                                CarEngineFord_V6, CarEngineFord_V8_292, CarEngineFord_V8_351};
const ManifoldType kManifolds[] = {MANIFOLD_2BARREL, MANIFOLD_4BARREL, MANIFOLD_TRIPLE_2BARREL,
                                   MANIFOLD_DUAL_QUAD, MANIFOLD_RACING};
const CarburetorType kCarbs[] = {CARB_2BARREL, CARB_4BARREL, CARB_4BARREL_RACING};

bool IsV6(CarEngine_t e) { return e == CarEngineChrysler_V6 || e == CarEngineGM_V6 || e == CarEngineFord_V6; }
int Tier(CarEngine_t e) { return IsV6(e) ? 0 : (e == CarEngineChrysler_V8_285 || e == CarEngineGM_V8_282 ||
                                                e == CarEngineFord_V8_292) ? 1 : 2; }

// BAY_LAYOUT[grade][0]; the 2-barrel's is rewritten 4 on a V6, 5 on a V8.
int FirstSlot(ManifoldType m, CarEngine_t e) {
    switch (m) {
        case MANIFOLD_2BARREL: return IsV6(e) ? 4 : 5;
        case MANIFOLD_4BARREL: return 6;
        case MANIFOLD_TRIPLE_2BARREL: return 7;
        case MANIFOLD_DUAL_QUAD: return 10;
        default: return 12;
    }
}

const SDL_Point kSlot[10] = {{90, 70}, {98, 70}, {94, 70}, {64, 70}, {90, 70},
                             {115, 70}, {72, 71}, {111, 71}, {71, 69}, {115, 69}};

}

TEST_CASE("engine bolt per block") {
    DosArt dos;
    const SDL_Point bolt[3] = {{109, 112}, {120, 111}, {124, 116}};
    for (CarEngine_t e : kEngines) {
        CAPTURE(e);
        const SDL_Point a = EngineBayScrewAnchor(0, e, MANIFOLD_2BARREL, CARB_2BARREL);
        CHECK(a.x == bolt[Tier(e)].x - 2 + kOx);
        CHECK(a.y == bolt[Tier(e)].y + kOy);
    }
}

TEST_CASE("the 2-barrel manifold is picture 80 on a V6, 81 on a V8") {
    DosArt dos;
    for (CarEngine_t e : kEngines) {
        CAPTURE(e);
        const bool narrow = ManifoldBodyIsNarrow(MANIFOLD_2BARREL, e);
        CHECK(narrow == IsV6(e));
        CHECK(ManifoldBodyIsNarrow(MANIFOLD_TRIPLE_2BARREL, e));
        CHECK_FALSE(ManifoldBodyIsNarrow(MANIFOLD_4BARREL, e));
    }
    CHECK(DosSr1PictureForAmiga(ENGINE_MANIFOLD5) - HOT_DATA_SPRITE_BASE == 80);
    CHECK(DosSr1PictureForAmiga(ENGINE_MANIFOLD4) - HOT_DATA_SPRITE_BASE == 81);
    CHECK(DosSr1PictureForAmiga(ENGINE_MANIFOLD3) - HOT_DATA_SPRITE_BASE == 82);
    CHECK(DosSr1PictureForAmiga(ENGINE_MANIFOLD6) - HOT_DATA_SPRITE_BASE == 79);
    CHECK(DosSr1PictureForAmiga(ENGINE_MANIFOLD2) - HOT_DATA_SPRITE_BASE == 83);
    CHECK(DosSr1PictureForAmiga(ENGINE_MANIFOLD1) - HOT_DATA_SPRITE_BASE == 104);
}

TEST_CASE("manifold bolts: (68,74), then (144,74) on pictures 79/80, else (160,74)") {
    DosArt dos;
    for (CarEngine_t e : kEngines) {
        for (ManifoldType m : kManifolds) {
            CAPTURE(e);
            CAPTURE(m);
            const bool narrow = m == MANIFOLD_TRIPLE_2BARREL || (m == MANIFOLD_2BARREL && IsV6(e));
            const SDL_Point l = EngineBayScrewAnchor(1, e, m, CARB_2BARREL);
            const SDL_Point r = EngineBayScrewAnchor(2, e, m, CARB_2BARREL);
            CHECK(l.x == 68 - 2 + kOx);
            CHECK(l.y == 74 + kOy);
            CHECK(r.x == (narrow ? 144 : 160) - 2 + kOx);
            CHECK(r.y == 74 + kOy);
        }
    }
}

TEST_CASE("every carb and both its bolts follow the manifold's slots") {
    DosArt dos;
    const SDL_Rect asset = {0, 0, 32, 20};
    for (CarEngine_t e : kEngines) {
        for (ManifoldType m : kManifolds) {
            for (int i = 0; i < CarburetorsPerManifold(m); i++) {
                const SDL_Point s = kSlot[FirstSlot(m, e) + i - 4];
                CAPTURE(e);
                CAPTURE(m);
                CAPTURE(i);
                const SDL_Rect r = CarbBodyRect(asset, m, e, i);
                CHECK(r.x == s.x + kOx);
                CHECK(r.y == s.y + kOy - asset.h);
                for (CarburetorType c : kCarbs) {
                    CAPTURE(c);
                    const SDL_Point off1 = c == CARB_2BARREL ? SDL_Point{10, -1} : SDL_Point{11, -1};
                    const SDL_Point off2 = c == CARB_2BARREL ? SDL_Point{21, -1} : SDL_Point{29, -1};
                    const SDL_Point a = EngineBayScrewAnchor(3 + i, e, m, c);
                    const SDL_Point b = EngineBayScrewAnchor(6 + i, e, m, c);
                    CHECK(a.x == s.x + off1.x - 2 + kOx);
                    CHECK(a.y == s.y + off1.y + kOy);
                    CHECK(b.x == s.x + off2.x - 2 + kOx);
                    CHECK(b.y == s.y + off2.y + kOy);
                }
            }
        }
    }
}

TEST_CASE("bolt numbering: 3..5 and 6..8 are each carb's first and second") {
    for (int i = 0; i < 3; i++) {
        CHECK(EngineBayScrewCarb(3 + i) == i);
        CHECK(EngineBayScrewCarb(6 + i) == i);
    }
    for (int i = 0; i < 3; i++) CHECK(EngineBayScrewCarb(i) == -1);
}

}

TEST_SUITE("Engine bay layout, whole bay") {

namespace {
SDL_Rect FakeSize(AmigaLibAsset a) { return {0, 0, 20 + (int)a % 7, 10 + (int)a % 5}; }
}

TEST_CASE("each carb's bolts follow that carb, not the first one") {
    SrLibSetDosArt(SrDosArt::Sr1);
    BayParts p;
    p.engine = CarEngineFord_V8_351;
    p.manifold = MANIFOLD_DUAL_QUAD;
    p.carbs[0] = CARB_2BARREL;
    p.carbs[1] = CARB_4BARREL_RACING;
    const BayLayout l = ComputeBayLayout(p, FakeSize);
    for (int s = 3; s < kEngineBayScrewCount; s++) {
        CAPTURE(s);
        const int mount = EngineBayScrewCarb(s);
        const SDL_Point own = EngineBayScrewAnchor(s, p.engine, p.manifold, p.carbs[mount]);
        CHECK(l.screws[s].x == own.x);
        CHECK(l.screws[s].y == own.y);
    }
    CHECK(l.screws[7].x - l.screws[4].x == 18);
    CHECK(l.screws[6].x - l.screws[3].x == 11);
    SrLibSetDosArt(SrDosArt::Off);
}

TEST_CASE("parts, wires and pictures come from the same tables") {
    for (SrDosArt art : {SrDosArt::Off, SrDosArt::Sr1}) {
        SrLibSetDosArt(art);
        for (CarEngine_t e : {CarEngineGM_V6, CarEngineFord_V8_292, CarEngineChrysler_V8_340}) {
            for (ManifoldType m : {MANIFOLD_2BARREL, MANIFOLD_4BARREL, MANIFOLD_TRIPLE_2BARREL,
                                   MANIFOLD_DUAL_QUAD, MANIFOLD_RACING}) {
                CAPTURE(e);
                CAPTURE(m);
                BayParts p;
                p.engine = e;
                p.manifold = m;
                const BayLayout l = ComputeBayLayout(p, FakeSize);
                CHECK(l.parts[0].asset == EngineBodyAsset(e));
                CHECK(Same(l.parts[0].rect, EngineBodyRect(FakeSize(EngineBodyAsset(e)), e)));
                CHECK(l.parts[1].asset == ManifoldBodyAsset(m, e));
                CHECK(Same(l.parts[1].rect, ManifoldBodyRect(FakeSize(ManifoldBodyAsset(m, e)), m)));
                for (int i = 0; i < kMaxCarburetors; i++) {
                    CHECK(Same(l.parts[2 + i].rect, CarbBodyRect(FakeSize(ENGINE_CARB_2BARREL), m, e, i)));
                }
                CHECK(l.wire[0].asset == ENGINE_WIRE_ATTACHED);
                CHECK(l.wire[1].asset == ENGINE_WIRE_DETACHED);
                CHECK(Same(l.wire[1].rect, EngineWireRect(FakeSize(ENGINE_WIRE_DETACHED), e)));
            }
        }
    }
    SrLibSetDosArt(SrDosArt::Off);
}

TEST_CASE("the V6 gets the narrow 2-barrel body, a V8 the wide one") {
    CHECK(ManifoldBodyAsset(MANIFOLD_2BARREL, CarEngineGM_V6) == ENGINE_MANIFOLD5);
    CHECK(ManifoldBodyAsset(MANIFOLD_2BARREL, CarEngineGM_V8_282) == ENGINE_MANIFOLD4);
    CHECK(EngineBodyAsset(CarEngineFord_V6) == ENGINE_V6);
    CHECK(EngineBodyAsset(CarEngineFord_V8_292) == ENGINE_V8);
    CHECK(EngineBodyAsset(CarEngineFord_V8_351) == ENGINE_V8_BIG);
}

TEST_CASE("each part's screws: Amiga carbs have one, DOS carbs two") {
    const int amiga[kEngineBayPartSlots][2] = {{0, -1}, {1, 2}, {3, -1}, {4, -1}, {5, -1}};
    const int dos[kEngineBayPartSlots][2] = {{0, -1}, {1, 2}, {3, 6}, {4, 7}, {5, 8}};
    for (int d = 0; d < 2; d++) {
        SrLibSetDosArt(d ? SrDosArt::Sr1 : SrDosArt::Off);
        const auto& want = d ? dos : amiga;
        for (int part = 0; part < kEngineBayPartSlots; part++) {
            for (int n = 0; n < 2; n++) {
                CHECK((n < EngineBayScrewCount(part) ? EngineBayScrew(part, n) : -1) == want[part][n]);
                if (want[part][n] >= 0) CHECK(EngineBayScrewPart(want[part][n]) == part);
            }
        }
        for (int i = 0; i < kEngineBayScrewCount; i++) CHECK(EngineBayScrewExists(i) == (i < 6 || d == 1));
    }
    SrLibSetDosArt(SrDosArt::Off);
}

}
