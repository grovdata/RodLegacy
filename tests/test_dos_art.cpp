#include <doctest/doctest.h>
#include "parsers/libp.h"
#include "dialogs/dos_ui.h"
#include "parsers/carcolor.h"

#include <cstdlib>
#include <set>
#include <vector>

TEST_SUITE("DosArt") {

TEST_CASE("every mapped Street Rod picture is within the DOS libs") {
    // SR1 LIB1 holds 9 pictures, LIB2 268.
    int mapped = 0;
    for (int id = 0; id < 400; id++) {
        const int pic = DosSr1PictureForAmiga(id);
        if (pic < 0) continue;
        mapped++;
        if (pic >= HOT_DATA_SPRITE_BASE) {
            CHECK(pic - HOT_DATA_SPRITE_BASE < 268);
        } else {
            CHECK(pic < 9);
        }
    }
    CHECK(mapped > 40);
}

TEST_CASE("transmissions map one-to-one onto the DOS grade pictures") {
    std::set<int> pics;
    for (int id : {ENGINE_TRANSMISSION1, ENGINE_TRANSMISSION2, ENGINE_TRANSMISSION3, ENGINE_TRANSMISSION4}) {
        pics.insert(DosSr1PictureForAmiga(id));
    }
    CHECK(pics == std::set<int>{1099, 1100, 1101, 1102});
}

TEST_CASE("every mapped Street Rod 2 picture is within the DOS libs") {
    // SR2 LIB1 4 pictures, LIB2 212, LIB3 83.
    const int counts[] = {4, 212, 83};
    int mapped = 0;
    for (int id = 0; id < 400; id++) {
        const int pic = DosSr2PictureForAmiga(id);
        if (pic < 0) continue;
        mapped++;
        REQUIRE(pic / 1000 < 3);
        CHECK(pic % 1000 < counts[pic / 1000]);
    }
    CHECK(mapped > 40);
}

TEST_CASE("Street Rod 2 interface art keeps its DOS pictures") {
    CHECK(DosSr2PictureForAmiga(SR2_ROSTER_SCREEN_CALIFORNIA_HIGHWAY_PATROL) == 1001);
    CHECK(DosSr2PictureForAmiga(SR2_ROSTER_SCREEN_BUTTON_LOAD) == 1004);
    CHECK(DosSr2PictureForAmiga(SR2_ROSTER_SCREEN_BUTTON_SAVE) == 1005);
    CHECK(DosSr2PictureForAmiga(SR2_ROSTER_SCREEN_BUTTON_FORGET_IT) == 1006);
    CHECK(DosSr2PictureForAmiga(SR2_KING_STREET_RODDERS) == 1209);
    CHECK(DosSr2PictureForAmiga(SR2_SPEECH_BUBBLE_ARROW_RIGHT) == 1057);
    CHECK(DosSr2PictureForAmiga(SR2_SPEECH_BUBBLE_ARROW_LEFT) == 1058);
    CHECK(DosSr2PictureForAmiga(SR2_SPEECH_BUBBLE_ARROW_LEFT_TWO_ROWS) == 1059);
}

TEST_CASE("the twelve Street Rod 2 headlines are twelve DOS pictures") {
    std::set<int> pics;
    for (int id : {SR2_HEADLINE_SOVIETS_FIRST_STRIKE, SR2_HEADLINE_JUDY_GARLAND_DEAD, SR2_HEADLINE_NASA_MONKEY_IN_SPACE,
                   SR2_HEADLINE_SPACE_MONKEY_DIES, SR2_HEADLINE_NIXON_VIETNAM, SR2_HEADLINE_DDT,
                   SR2_HEADLINE_GREEN_BERET_SAIGON, SR2_HEADLINE_NIXON_VISITS, SR2_HEADLINE_KENNEDY_CAR_ACCIDENT,
                   SR2_HEADLINE_WOODSTOCK, SR2_HEADLINE_PLANE_HIJACKED, SR2_HEADLINE_KHADAFY}) {
        pics.insert(DosSr2PictureForAmiga(id));
    }
    CHECK(pics.size() == 12);
    CHECK(pics.count(-1) == 0);
}

TEST_CASE("a Street Rod 2 directory record is 28 bytes") {
    // Two records: 16x2 masked at offset 0, 320x200 at offset 5.
    std::vector<uint8_t> lib = {2, 0};
    auto record = [&](int w, int h, int masked, uint32_t off, int size) {
        for (int v : {w & 255, w >> 8, h & 255, h >> 8, 4, masked}) lib.push_back(static_cast<uint8_t>(v));
        for (int i = 0; i < 16; i++) lib.push_back(0);
        for (int b = 0; b < 4; b++) lib.push_back(static_cast<uint8_t>(off >> (8 * b)));
        lib.push_back(static_cast<uint8_t>(size));
        lib.push_back(0);
    };
    record(16, 2, 1, 0, 5);
    record(320, 200, 0, 5, 3);
    BitmapParser bp;
    const auto entries = bp.ReadEntriesDOS(lib, true);
    REQUIRE(entries.first == 2);
    CHECK(entries.second[0].type == 1);
    CHECK(entries.second[0].sizeDecoded == 16);
    CHECK(entries.second[1].width == 320);
    CHECK(entries.second[1].sizeDecoded == 32000);
    CHECK(entries.second[1].offset == 5);
    CHECK(entries.second[1].dataStart == 2 + 2 * 28);
}

TEST_CASE("Street Rod 2 packing: 00 00 and FF 00 are the first two token bytes") {
    DOSBitmapEntry_t e = {};
    e.width = 8;
    e.height = 1;
    e.rleDictionary[0] = 0x12;
    e.rleDictionary[1] = 0x34;
    const std::vector<uint8_t> packed = {0xBC, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x01};
    BitmapParser bp;
    CHECK(bp.UnpackDataDOS(e, packed) == std::vector<uint8_t>{0x00, 0xFF, 0x00, 0x00});
    e.sr2 = true;
    CHECK(bp.UnpackDataDOS(e, packed) == std::vector<uint8_t>{0x12, 0x34, 0x00, 0x00});
}

TEST_CASE("SR2_DATA car blocks: picture, overlays, layout and hot spots") {
    std::vector<uint8_t> d(0x91A, 0);
    auto put16 = [&](size_t at, int v) { d[at] = static_cast<uint8_t>(v); d[at + 1] = static_cast<uint8_t>(v >> 8); };
    put16(0x18C + 16, 1025);
    put16(0x344 + 2, 1024);
    put16(0x344 + 8, 1019);
    for (int k = 0; k < 12; k++) d[0x420 + k] = static_cast<uint8_t>(k + 1);
    for (int k = 0; k < 20; k++) d[0x528 + k] = static_cast<uint8_t>(100 + k);
    DataParser dp;
    const std::vector<CarSpriteRefs> s = dp.ParseCarSpritesDOSSr2(d);
    REQUIRE(s.size() == 22);
    CHECK(s[0].body == 25);
    CHECK(s[0].choppedRoof == 24);
    CHECK(s[0].airScoop == -1);
    CHECK(s[0].frontBumperStripped == 19);
    int count = 0;
    CarMetadata_t* m = dp.ReadCarLayoutDOSSr2(d, &count);
    REQUIRE(m != nullptr);
    CHECK(count == 22);
    CHECK(m[0].offsets.offsetXRearTire == 1);
    CHECK(m[0].offsets.offsetYFrontBumper == 10);
    CHECK(m[0].offsets.offsetXGasCap == 11);
    CHECK(m[0].offsets.offsetYGasCap == 12);
    CHECK(m[0].clickBoxes.clickBoxRearBumper.x == 100);
    CHECK(m[0].clickBoxes.clickBoxFrontBumper.height == 119);
    free(m);
    CHECK(dp.ParseCarSpritesDOSSr2(std::vector<uint8_t>(100)).empty());
}

TEST_CASE("DOS Street Rod 2 car_draw ground lines and centring") {
    SrLibSetDosArt(SrDosArt::Sr2);
    CHECK(SrLibQueryGetCarRoofYOffset(SCENE_GARAGE, 61, SrGame::SR2) == 0x9E - 60);
    CHECK(SrLibQueryGetCarRoofYOffset(SCENE_DINER, 61, SrGame::SR2) == 0xA8 - 60);
    CHECK(SrLibQueryGetCarRoofYOffset(SCENE_GAS_STATION, 61, SrGame::SR2) == 0xB9 - 60);
    CHECK(SrLibQueryGetCarIdleX(SCENE_GARAGE, 256) == 32);
    CHECK(SrLibQueryGetCarIdleX(SCENE_GARAGE, 248) == 40);
    SrLibSetDosArt(SrDosArt::Off);
    CHECK(SrLibQueryGetCarRoofYOffset(SCENE_GARAGE, 61, SrGame::SR2) == 151 - 61);
}

TEST_CASE("Street Rod screens reused by Street Rod 2 map into its LIB2") {
    int mapped = 0;
    for (int id = 0; id < 400; id++) {
        const int pic = DosSr2PictureForSr1Screen(id);
        if (pic < 0) continue;
        mapped++;
        CHECK(pic >= 1000);
        CHECK(pic < 1212);
    }
    CHECK(mapped == 16);
    CHECK(DosSr2PictureForSr1Screen(KING_STREET_RODDERS) == 1209);
    CHECK(DosSr2PictureForSr1Screen(SPEECH_BUBBLE_ARROW_LEFT_TWO_ROWS) == 1059);
}

TEST_CASE("SR2_SHP format A: colour runs over the LOD's spans, format B sets empty") {
    // One set, one LOD: colour 9 for 2 spans, colour 4 for 1, then a 0 count.
    std::vector<uint8_t> shp = {1, 0, 0, 0, 0, 0,
                                9, 2, 4, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                0xFF, 0xF4, 2,  0, 0xF5, 3,  1, 0xF6, 1};
    std::vector<uint8_t> dir(26 * 8, 0);
    dir[4] = static_cast<uint8_t>(shp.size());
    const auto sets = ParseDosSr2Shapes(shp, dir);
    REQUIRE(sets.size() == 26);
    REQUIRE(sets[0].size() == 1);
    const auto& lines = sets[0][0];
    REQUIRE(lines.size() == 3);
    CHECK(lines[0].dx == -1);
    CHECK(lines[0].dy == -12);
    CHECK(lines[0].w == 2);
    CHECK(lines[0].colour == 9);
    CHECK(lines[2].colour == 4);
    CHECK(sets[24].empty());
}

TEST_CASE("Street Rod 2 driver faces follow SR2_DATA's people") {
    CHECK(DosSr2PictureForAmiga(SR2_DRIVER_PHIL) == 1161);
    CHECK(DosSr2PictureForAmiga(SR2_DRIVER_PHIL + 19) == 1180);
    CHECK(DosSr2PictureForAmiga(SR2_DRIVER_PHIL + 20) == 1152);
    CHECK(DosSr2PictureForAmiga(SR2_DRIVER_PHIL + 21) == 1182);
}

TEST_CASE("SR2_SHP format B: groups of seven variants, spans in record order") {
    // Set 23: one group, 2 variants; variant 0 one span in colour 7, variant 1 two spans in colour 3.
    std::vector<uint8_t> shp = {1, 0, 2, 0, 0, 0, 0, 0,  0, 0, 0, 0};
    const uint8_t r0[16] = {7, 1}, r1[16] = {3, 2};
    shp.insert(shp.end(), r0, r0 + 16);
    shp.insert(shp.end(), r1, r1 + 16);
    for (uint8_t b : {1, 2, 3,  4, 5, 6,  7, 8, 9}) shp.push_back(b);
    std::vector<uint8_t> dir(26 * 8, 0);
    dir[23 * 8 + 4] = static_cast<uint8_t>(shp.size());
    const auto sets = ParseDosSr2ShapesB(shp, dir);
    REQUIRE(sets.size() == 3);
    REQUIRE(sets[0].size() == 1);
    REQUIRE(sets[0][0].size() == 2);
    REQUIRE(sets[0][0][0].size() == 1);
    CHECK(sets[0][0][0][0].colour == 7);
    REQUIRE(sets[0][0][1].size() == 2);
    CHECK(sets[0][0][1][1].dx == 7);
    CHECK(sets[0][0][1][1].colour == 3);
}

TEST_CASE("DOS dialog schemes follow the Amiga look unless a screen names its own") {
    const SDL_Color grey = {0x90, 0x90, 0x90, 255}, green = {0, 208, 0, 255}, blue = {0, 111, 239, 255};
    auto same = [](SDL_Color a, const SrLibColor& b) { return a.r == b.r && a.g == b.g && a.b == b.b; };
    SrLibSetDosArt(SrDosArt::Sr1);
    CHECK(dosui::Resolve(dosui::kAuto, grey) == dosui::kGrey);
    CHECK(dosui::Resolve(dosui::kAuto, green) == dosui::kGreen);
    CHECK(dosui::Resolve(dosui::kWhite, grey) == dosui::kWhite);
    CHECK(same(dosui::PanelFill(dosui::kGreen, green), DOS_PALETTE[9]));
    CHECK(same(dosui::Frame(dosui::kGreen, blue), DOS_PALETTE[15]));
    CHECK(same(dosui::PanelFill(dosui::kGrey, grey), DOS_PALETTE[5]));
    CHECK(same(dosui::PanelText(dosui::kWhite, {255, 255, 255, 255}), DOS_PALETTE[1]));
    CHECK(same(dosui::ButtonFrame(true, grey, {}), DOS_PALETTE[4]));
    CHECK(same(dosui::ButtonFrame(false, grey, {}), DOS_PALETTE[1]));
    SrLibSetDosArt(SrDosArt::Off);
    CHECK(same(dosui::PanelFill(dosui::kGreen, green), {0, 208, 0, 255}));
}

TEST_CASE("unmapped asset") {
    CHECK(DosSr1PictureForAmiga(JAIL) == -1);
}

TEST_CASE("DOS paints: the first 6 are their own, the Amiga-only ones the nearest, the King's kept") {
    for (int c = 0; c < kDosPaintCount; c++) CHECK(NearestDosPaint(static_cast<StandardCarColor>(c)) == c);
    for (int c = kDosPaintCount; c < CarColorCount; c++) {
        CHECK(NearestDosPaint(static_cast<StandardCarColor>(c)) < kDosPaintCount);
    }
    CHECK(NearestDosPaint(CarColorTurquoise) == CarColorCyan);
    CHECK(NearestDosPaint(CarColorOrange) == CarColorRed);
    CHECK(NearestDosPaint(CarColorKing) == CarColorKing);
}

}
