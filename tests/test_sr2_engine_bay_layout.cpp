#include <doctest/doctest.h>

#include "car/sr2_engine_bay_layout.h"

// Every number is from a live capture of the original's blits: V6, 2-barrel manifold, 2-barrel carburettor.
TEST_CASE("SR2 bay layout matches the original's draws for a V6 with a 2-barrel setup") {
    Sr2BayLayout l = ComputeSr2BayLayout(0, 0, 0, 1);
    CHECK(l.engine.asset == 8);
    CHECK(l.engine.at.x == 79);
    CHECK(l.engine.at.y == 68);
    CHECK(l.manifold.asset == 12);
    CHECK(l.manifold.at.x == 124);
    CHECK(l.manifold.at.y == 75);
    REQUIRE(l.bodyScrews.size() == 4);
    CHECK(l.bodyScrews[0].at.x == 135);
    CHECK(l.bodyScrews[0].at.y == 89);
    CHECK(l.bodyScrews[1].at.x == 182);
    CHECK(l.bodyScrews[2].at.x == 130);
    CHECK(l.bodyScrews[2].at.y == 103);
    CHECK(l.bodyScrews[3].at.x == 186);
    CHECK(l.carbs[0].present);
    CHECK(l.carbs[0].asset == 14);
    CHECK(l.carbs[0].at.x == 100);
    CHECK(l.carbs[0].at.y == 61);
    REQUIRE(l.carbScrews[0].size() == 2);
    CHECK(l.carbScrews[0][0].at.x == 143);
    CHECK(l.carbScrews[0][0].at.y == 101);
    CHECK(l.carbScrews[0][1].at.x == 170);
    CHECK(l.airFilters[0].present);
    CHECK(l.airFilters[0].at.x == 144);
    CHECK(l.airFilters[0].at.y == 65);
}

TEST_CASE("SR2 bay layout: a V8 sits lower than a V6, injection has no carburettors") {
    Sr2BayLayout v8 = ComputeSr2BayLayout(1, 1, 1, 1);
    CHECK(v8.engine.at.y == 58);
    CHECK(v8.engine.asset == 9);
    Sr2BayLayout fi = ComputeSr2BayLayout(2, 7, 1, 0);
    CHECK_FALSE(fi.carbs[0].present);
    CHECK(fi.engine.asset == 21);
    CHECK(fi.manifold.asset == 30);
    Sr2BayLayout sc = ComputeSr2BayLayout(2, 8, 1, 0);
    CHECK(sc.bodyScrews.size() == 6);
}

TEST_CASE("DOS Street Rod 2 bay: parts bottom-aligned on their seats, one bolt each but two on the manifold") {
    // Small V8, 2-barrel manifold, one 2-barrel carburettor: context 5.
    Sr2DosBayLayout v8 = ComputeSr2DosBayLayout(1, 0, 0, 1);
    CHECK(v8.engine.pic == 1062);
    CHECK(v8.engine.at.x == 26 + 0x18);
    CHECK(v8.engine.at.y == 171 - 112);
    CHECK(v8.manifold.pic == 1066);
    CHECK(v8.manifold.at.y == 0x5B - 34);
    CHECK(v8.carbs[0].pic == 1069);
    CHECK(v8.carbs[0].at.x == 87 + 0x18);
    CHECK(v8.bolts[0].x == 166);
    CHECK(v8.bolts[1].x == 0x4B);
    CHECK(v8.bolts[2].x == 0x9A);
    CHECK(v8.bolts[3].x == 87 + 20);
    CHECK(v8.bolts[3].y == 66 - 5);
    CHECK(v8.carbs[1].pic == 0);

    // A V-6 takes the narrow manifold, its right bolt further in.
    Sr2DosBayLayout v6 = ComputeSr2DosBayLayout(0, 0, 0, 1);
    CHECK(v6.manifold.pic == 1065);
    CHECK(v6.bolts[2].x == 0x84);
    CHECK(v6.carbs[0].at.x == 80 + 0x18);

    // The supercharger has no carburettors and sits a pixel left.
    Sr2DosBayLayout sc = ComputeSr2DosBayLayout(2, 8, 0, 0);
    CHECK(sc.manifold.pic == 1208);
    CHECK(sc.manifold.at.x == 0x38 + 0x18 - 1);
    CHECK(sc.bolts[2].x == 0x9B);
    for (const Sr2DosBayPart& c : sc.carbs) CHECK(c.pic == 0);
}
