// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Hand-derived checks for the MaidenheadLocator.cs port. Golden values from
// upstream (docs/golden-requests.md, G2) will be added on top of these.

#include "jetsked/core/maidenhead.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

using Catch::Approx;
using jetsked::geo::GeoPoint;
namespace mh = jetsked::maidenhead;
using mh::Position;

TEST_CASE("locator validation", "[core][maidenhead]")
{
    for (const char *ok : {"JO", "JO50", "jo50vs", "KO24pq", "KO24PQ05", "JO50vs48ax", "AA00aa00aa",
                           "RR99xx99xx", "JO50vs48ax00aa00aa"}) {
        INFO(ok);
        CHECK(mh::isValid(ok));
    }
    for (const char *bad : {"", "J", "JO5", "JO5O", "JO50v", "ZZ00", "JO50yy", "JO50vs4", "KO24pq05zz",
                            "JO50vs48ax00aa00aa00", "J O50"}) {
        INFO(bad);
        CHECK_FALSE(mh::isValid(bad));
    }
}

TEST_CASE("deviation D12: the first pair must be A-R", "[core][maidenhead][deviation]")
{
    // Upstream MaidenheadLocator.Check accepted S-X in the first pair, which
    // LatLonFromLoc then rejected.
    CHECK(mh::isValid("RR00"));
    CHECK_FALSE(mh::isValid("SS00"));
    CHECK_FALSE(mh::isValid("JX00"));
    CHECK(mh::isValid("JO50xx")); // X is fine from the third pair on
}

TEST_CASE("locator centre and corners", "[core][maidenhead]")
{
    // JO50: lon 10..12, lat 50..51.
    const auto c = mh::toLatLon("JO50");
    REQUIRE(c);
    CHECK(c->lat_deg == Approx(50.5));
    CHECK(c->lon_deg == Approx(11.0));

    struct Case {
        Position pos;
        double lat, lon;
    };
    for (const Case &k : {Case{Position::TopLeft, 51, 10}, Case{Position::TopMiddle, 51, 11},
                          Case{Position::TopRight, 51, 12}, Case{Position::MiddleLeft, 50.5, 10},
                          Case{Position::MiddleMiddle, 50.5, 11}, Case{Position::MiddleRight, 50.5, 12},
                          Case{Position::BottomLeft, 50, 10}, Case{Position::BottomMiddle, 50, 11},
                          Case{Position::BottomRight, 50, 12}}) {
        const auto p = mh::toLatLon("jo50", k.pos);
        REQUIRE(p);
        CHECK(p->lat_deg == Approx(k.lat));
        CHECK(p->lon_deg == Approx(k.lon));
    }

    // KO24pq: lon 25.25..25.3333, lat 54.6667..54.7083.
    const auto kp = mh::toLatLon("KO24pq");
    REQUIRE(kp);
    CHECK(kp->lon_deg == Approx(25.0 + 0.25 + 1.0 / 24.0));
    CHECK(kp->lat_deg == Approx(54.0 + 16.0 / 24.0 + 1.0 / 48.0));

    const auto b = mh::bounds("JO50");
    REQUIRE(b);
    CHECK(*b ==
          jetsked::geo::GeoRect{.min_lat_deg = 50, .min_lon_deg = 10, .max_lat_deg = 51, .max_lon_deg = 12});

    CHECK_FALSE(mh::toLatLon("JO5").has_value());
    CHECK_FALSE(mh::toLatLon("ZZ00").has_value());
    CHECK_FALSE(mh::bounds("").has_value());
}

TEST_CASE("locator from a position", "[core][maidenhead]")
{
    const GeoPoint vilnius{.lat_deg = 54.6872, .lon_deg = 25.2797};
    CHECK(mh::fromLatLon(vilnius, true, 1) == "KO");
    CHECK(mh::fromLatLon(vilnius, true, 2) == "KO24");
    CHECK(mh::fromLatLon(vilnius, true, 3) == "KO24pq");
    CHECK(mh::fromLatLon(vilnius, false, 3) == "KO24PQ");
    CHECK(mh::fromLatLon(vilnius, true, 0)->size() == 2);   // clamped to 1 pair
    CHECK(mh::fromLatLon(vilnius, true, 99)->size() == 18); // clamped to 9 pairs

    CHECK(mh::fromLatLon({0, 0}, true, 3) == "JJ00aa");
    CHECK(mh::fromLatLon({-90, -180}, true, 3) == "AA00aa");
    CHECK_FALSE(mh::fromLatLon({91, 0}, true, 3).has_value());
}

TEST_CASE("deviation D13: 90N and 180E fall into the last field", "[core][maidenhead][deviation]")
{
    // Upstream produced the invalid "SS00AA" here.
    CHECK(mh::fromLatLon({90, 180}, true, 3) == "RR99xx");
    CHECK(mh::fromLatLon({90, 0}, true, 2) == "JR09");
}

TEST_CASE("round trip lands inside the cell", "[core][maidenhead]")
{
    for (int i = 0; i < 25; ++i) {
        const double lat = -89.5 + 7.3 * i;
        for (int j = 0; j < 33; ++j) {
            const double lon = -179.5 + 11.1 * j;
            for (int pairs = 1; pairs <= 5; ++pairs) {
                const GeoPoint p{.lat_deg = lat, .lon_deg = lon};
                const auto loc = mh::fromLatLon(p, false, pairs);
                REQUIRE(loc);
                REQUIRE(mh::isValid(*loc));
                const auto box = mh::bounds(*loc);
                REQUIRE(box);
                INFO(*loc << " for " << lat << "," << lon);
                CHECK(lat >= box->min_lat_deg - 1e-9);
                CHECK(lat <= box->max_lat_deg + 1e-9);
                CHECK(lon >= box->min_lon_deg - 1e-9);
                CHECK(lon <= box->max_lon_deg + 1e-9);
                // The centre of a cell maps back to the same locator.
                CHECK(mh::fromLatLon(*mh::toLatLon(*loc), false, pairs) == loc);
            }
        }
    }
}

TEST_CASE("precise positions and automatic length", "[core][maidenhead]")
{
    const GeoPoint centre = *mh::toLatLon("KO24pq");
    CHECK_FALSE(mh::isPrecise(centre, 3));
    const GeoPoint vilnius{.lat_deg = 54.6872, .lon_deg = 25.2797};
    CHECK(mh::isPrecise(vilnius, 3));

    // A locator centre stops growing at 3 pairs; a real position grows to the limit.
    CHECK(mh::fromLatLon(centre, true, 5, true) == "KO24pq");
    CHECK(mh::fromLatLon(vilnius, true, 5, true)->size() == 10);
    CHECK(mh::fromLatLon(vilnius, true, 4, true)->size() == 8);
}

TEST_CASE("normalize letter case", "[core][maidenhead]")
{
    CHECK(mh::normalize("ko24PQ", true) == "KO24pq");
    CHECK(mh::normalize("ko24pq", false) == "KO24PQ");
    CHECK_FALSE(mh::normalize("KO2", true).has_value());
}

TEST_CASE("sub-grids", "[core][maidenhead]")
{
    const auto all = mh::subGrids("KO24", mh::SubGridsFilter::All, false, false);
    REQUIRE(all.size() == std::size_t{24} * 24);
    CHECK(all.front() == "KO24AA");
    CHECK(all[1] == "KO24AB"); // latitude varies fastest
    CHECK(all.back() == "KO24XX");
    CHECK(mh::subGrids("KO24", mh::SubGridsFilter::All, true, true).front() == "KO24xx");

    const auto top = mh::subGrids("KO24", mh::SubGridsFilter::Top, false, false);
    REQUIRE(top.size() == 24);
    for (const auto &s : top)
        CHECK(s.back() == 'X');
    const auto left = mh::subGrids("KO24", mh::SubGridsFilter::Left, false, false);
    REQUIRE(left.size() == 24);
    for (const auto &s : left)
        CHECK(s[4] == 'A');
    CHECK(mh::subGrids("KO", mh::SubGridsFilter::Right, false, false).front() == "KO90");
    CHECK(mh::subGrids("KO2", mh::SubGridsFilter::All, false, false).empty());
}
