#include "doctest/doctest.h"

#include "audio/c64_engine.h"
#include "audio/c64_sid.h"

TEST_SUITE("C64Sid") {

TEST_CASE("engine: me.o pitch formula and the bay drone pitch") {
    CHECK(C64Engine::FreqForRpm(500) == 0x17D);    // the race's idle, $01F4
    CHECK(C64Engine::FreqForRpm(6000) == 0x6DC);
    CHECK(C64Engine::BayPitch(0) == 0x2C);
    CHECK(C64Engine::BayPitch(-3) == 0x20);
    CHECK(C64Engine::BayPitch(4) == 0x1C);
    CHECK(C64Engine::BayPitch(99) == 0x04);
}

}
