#include <doctest/doctest.h>
#include "parsers/libp.h"
#include "car/car_set.h"

#include <cstring>
#include <string>
#include <vector>

namespace {

void PutU16LE(std::vector<uint8_t>& buf, size_t at, uint16_t v) {
    buf[at] = static_cast<uint8_t>(v & 0xFF);
    buf[at + 1] = static_cast<uint8_t>(v >> 8);
}

// Car i gets price 100+i, tier i%9 and sprite numbers derived from i, so the parser cannot pass on a constant.
std::vector<uint8_t> MakeSyntheticHotData() {
    std::vector<uint8_t> buf(HOT_DATA_TEXT_START, 0);

    for (int i = 0; i < HOT_DATA_CAR_COUNT; ++i) {
        const size_t spec = HOT_DATA_CARSPEC_START + i * 10;
        PutU16LE(buf, spec, static_cast<uint16_t>(100 + i));
        buf[spec + 2] = static_cast<uint8_t>(i % 9);       // tier
        buf[spec + 3] = static_cast<uint8_t>(i + 1);       // listing order
        buf[spec + 4] = 0x02 | (1 << 4) | (3 << 6);        // Ford, tires 1, trans 3
        buf[spec + 5] = 1 | (4 << 3) | (2 << 6);           // engine 1, manifold 4, carb 2
        PutU16LE(buf, spec + 8, static_cast<uint16_t>(HOT_DATA_SPRITE_BASE + 40 + i));

        const size_t spr = HOT_DATA_CARSPRITES_START + i * 10;
        PutU16LE(buf, spr, 2);
        // The King (last entry) gets no variants, like the real files.
        const bool king = (i == HOT_DATA_CAR_COUNT - 1);
        PutU16LE(buf, spr + 2, king ? 0 : static_cast<uint16_t>(HOT_DATA_SPRITE_BASE + 200 + i));
        PutU16LE(buf, spr + 4, king ? 0 : static_cast<uint16_t>(HOT_DATA_SPRITE_BASE + 182));
        PutU16LE(buf, spr + 6, king ? 0 : static_cast<uint16_t>(HOT_DATA_SPRITE_BASE + 100 + i));
        PutU16LE(buf, spr + 8, king ? 0 : static_cast<uint16_t>(HOT_DATA_SPRITE_BASE + 150 + i));

        for (int f = 0; f < 12; ++f) {
            buf[HOT_DATA_OFFSETS_START + i * 12 + f] = static_cast<uint8_t>(i + f);
        }
        for (int f = 0; f < 20; ++f) {
            buf[HOT_DATA_CLICKBOX_START + i * 20 + f] = static_cast<uint8_t>(i * 2 + f);
        }
        for (int f = 0; f < 6; ++f) {
            buf[HOT_DATA_GASSTATION_START + i * 6 + f] = static_cast<uint8_t>(i * 3 + f);
        }
    }

    // Text blob: name line then a price line, per buyable car.
    size_t adOffset = 0;
    for (int i = 0; i < CAR_PLAYER_MODEL_COUNT; ++i) {
        PutU16LE(buf, HOT_DATA_CARSPEC_START + i * 10 + 6, static_cast<uint16_t>(adOffset));
        const std::string name = "19" + std::to_string(40 + i) + " Testmobile.";
        const std::string price = "Runs. $" + std::to_string(100 + i);
        for (const std::string& s : {name, price}) {
            buf.insert(buf.end(), s.begin(), s.end());
            buf.push_back(0);
            adOffset += s.size() + 1;
        }
    }
    return buf;
}

}

TEST_SUITE("HotDataDos") {

TEST_CASE("car spec fields round-trip through the Amiga-shaped struct") {
    const std::vector<uint8_t> buf = MakeSyntheticHotData();
    DataParser parser;
    const auto specs = parser.ParseCarSpecTableDOS(buf);
    REQUIRE(specs.size() == HOT_DATA_CAR_COUNT);

    for (int i = 0; i < HOT_DATA_CAR_COUNT; ++i) {
        CHECK(specs[i].Price() == 100 + i);
        CHECK(specs[i].car_class == i % 9);
        CHECK(specs[i].Brand() == 1);          // Ford: mask 2, collapsed by >>13
        CHECK(specs[i].TireClass() == 1);
        CHECK(specs[i].TransClass() == 3);
        CHECK(specs[i].EngineClass() == 1);
        CHECK(specs[i].ManifoldClass() == 4);
        CHECK(specs[i].CarbClass() == 2);
        CHECK(specs[i].BodyAsset() == 40 + i);
    }
}

TEST_CASE("brand mask maps to the same values the Amiga path produces") {
    std::vector<uint8_t> buf = MakeSyntheticHotData();
    DataParser parser;
    struct { uint8_t mask; int expected; } cases[] = {{1, 0}, {2, 1}, {4, 2}};
    for (const auto& c : cases) {
        buf[HOT_DATA_CARSPEC_START + 4] = c.mask;
        CHECK(parser.ParseCarSpecTableDOS(buf)[0].Brand() == c.expected);
    }
}

TEST_CASE("sprite refs drop the +1000 base and report missing variants as -1") {
    const std::vector<uint8_t> buf = MakeSyntheticHotData();
    DataParser parser;
    const auto sprites = parser.ParseCarSpritesDOS(buf);
    REQUIRE(sprites.size() == HOT_DATA_CAR_COUNT);

    CHECK(sprites[0].body == 40);
    CHECK(sprites[0].choppedRoof == 200);
    CHECK(sprites[0].airScoop == 182);
    CHECK(sprites[0].rearBumperStripped == 100);
    CHECK(sprites[0].frontBumperStripped == 150);

    const CarSpriteRefs& king = sprites[HOT_DATA_CAR_COUNT - 1];
    CHECK(king.body == 40 + HOT_DATA_CAR_COUNT - 1);
    CHECK(king.choppedRoof == -1);
    CHECK(king.rearBumperStripped == -1);
    CHECK(king.frontBumperStripped == -1);
}

TEST_CASE("metadata reader fills offsets, click boxes and classifieds") {
    const std::vector<uint8_t> buf = MakeSyntheticHotData();
    DataParser parser;
    int count = 0;
    CarMetadata_t* meta = parser.SrLibDataReadDataFromBufferDOS(buf.data(), buf.size(), &count);
    REQUIRE(meta != nullptr);
    REQUIRE(count == CAR_PLAYER_MODEL_COUNT);

    CHECK(meta[3].offsets.offsetXRearTire == 3);
    CHECK(meta[3].offsets.offsetYDecal == 3 + 11);
    // Gas cap comes from the gas station table, not the 12-byte offset record.
    CHECK(meta[3].offsets.offsetXGasCap == 3 * 3);
    CHECK(meta[3].offsets.offsetYGasCap == 3 * 3 + 1);

    // Rectangle order is rear bumper, chopped roof, transmission, engine, front bumper.
    CHECK(meta[2].clickBoxes.clickBoxRearBumper.x == 4);
    CHECK(meta[2].clickBoxes.clickBoxChoppedRoof.x == 8);
    CHECK(meta[2].clickBoxes.clickBoxFrontBumper.x == 20);
    CHECK(meta[2].clickBoxes.clickBoxGasCap.width == 12);
    CHECK(meta[2].clickBoxes.clickBoxRearWindow.width == 24);

    CHECK(std::string(meta[0].classified.carName) == "1940 Testmobile.");
    CHECK(meta[0].classified.year == 1940);
    CHECK(meta[0].classified.price == 100);
    CHECK(std::string(meta[4].classified.carName) == "1944 Testmobile.");
    CHECK(meta[4].classified.price == 104);

    for (int i = 0; i < count; i++) SrLibDataFreeClassified(&meta[i].classified);
    free(meta);
}

TEST_CASE("wheel Y bottom-aligns the wheel cell to the body sprite") {
    // The wheel cell is bottom-aligned to the body: 31 tall on lib.p, 28 in a DOS lib.
    int srse = -1;
    const std::vector<CarSetDef>& defs = GetCarSetDefs();
    for (int i = 0; i < (int)defs.size(); i++) {
        if (defs[i].id == "srse") srse = i;
    }
    REQUIRE(srse > 0);

    CHECK(CarSetWheelY(kAmigaCarSet, 69) == 38);  // 1940 Chevrolet 2-dr coupe, 232x69
    CHECK(CarSetWheelY(kAmigaCarSet, 54) == 23);  // 1961 Corvette, 216x54
    CHECK(CarSetWheelY(srse, 64) == 36);          // SE 1939 Pontiac 2-dr coupe, 240x64
    CHECK(CarSetWheelY(srse, 52) == 24);          // SE 1961 Chevrolet Impala, 264x52

    CHECK(CarSetWheelY(srse, 10) == 0);           // never negative
    CHECK(CarSetWheelY(-1, 64) == 0);             // unknown set
}

TEST_CASE("a truncated file is rejected rather than read out of bounds") {
    std::vector<uint8_t> buf = MakeSyntheticHotData();
    buf.resize(HOT_DATA_TEXT_START - 1);
    DataParser parser;
    int count = -1;
    CHECK(parser.ParseCarSpecTableDOS(buf).empty());
    CHECK(parser.ParseCarSpritesDOS(buf).empty());
    CHECK(parser.SrLibDataReadDataFromBufferDOS(buf.data(), buf.size(), &count) == nullptr);
    CHECK(count == 0);
}

}
