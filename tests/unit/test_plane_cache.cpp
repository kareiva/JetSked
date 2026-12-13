// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/aircraft/plane_cache.h"
#include "jetsked/core/geo.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <thread>
#include <vector>

using namespace jetsked;
using namespace jetsked::aircraft;
using Catch::Approx;
using std::chrono::seconds;

namespace {

constexpr PlaneCache::Clock::time_point kT0{seconds{1'800'000'000}};

PlaneInfo plane(const std::string &hex, PlaneCache::Clock::time_point t, double track = 90.0,
                double speed = 200.0, double alt = 10'000.0)
{
    PlaneInfo p;
    p.time = t;
    p.hex = hex;
    p.position = {.lat_deg = 50.0, .lon_deg = 11.0};
    p.alt_m = alt;
    p.track_deg = track;
    p.speed_mps = speed;
    return p;
}

} // namespace

TEST_CASE("the cache keeps the newest report", "[aircraft][cache]")
{
    PlaneCache c;
    CHECK(c.insertOrUpdateIfNewer(plane("AA0001", kT0)));
    CHECK_FALSE(c.insertOrUpdateIfNewer(plane("AA0001", kT0)));              // same time
    CHECK_FALSE(c.insertOrUpdateIfNewer(plane("AA0001", kT0 - seconds{5}))); // older
    CHECK(c.insertOrUpdateIfNewer(plane("AA0001", kT0 + seconds{5})));
    CHECK(c.size() == 1);
    CHECK(c.remove("AA0001"));
    CHECK(c.size() == 0);
}

TEST_CASE("planes are moved to the query time", "[aircraft][cache]")
{
    PlaneCache c;
    c.insertOrUpdateIfNewer(plane("AA0001", kT0));
    const auto p = c.get("AA0001", kT0 + seconds{60});
    REQUIRE(p);
    CHECK(p->time == kT0 + seconds{60});
    CHECK(geo::distanceKm({.lat_deg = 50.0, .lon_deg = 11.0}, p->position) == Approx(12.0).epsilon(1e-6));
    CHECK(geo::bearingDeg({.lat_deg = 50.0, .lon_deg = 11.0}, p->position) == Approx(90.0).epsilon(1e-3));
    // outside the TTL window
    CHECK_FALSE(c.get("AA0001", kT0 + seconds{301}));
    CHECK_FALSE(c.get("AA0001", kT0 - seconds{1}));
    CHECK(c.getAll(kT0 + seconds{301}).empty());
}

TEST_CASE("climb and turn rates are extrapolated", "[aircraft][cache]")
{
    // 300 m and 10 deg in 10 s → after another 10 s: +300 m, +10 deg
    const auto e = PlaneCache::extrapolate(plane("AA0001", kT0 + seconds{10}, 100.0, 200.0, 10'300.0),
                                           plane("AA0001", kT0, 90.0, 200.0, 10'000.0), kT0 + seconds{20});
    CHECK(e.alt_m == Approx(10'600.0));
    CHECK(e.track_deg == Approx(110.0));
    // implausible results fall back to the last values
    const auto wild = PlaneCache::extrapolate(plane("AA0001", kT0 + seconds{1}, 90.0, 200.0, 1'000.0),
                                              plane("AA0001", kT0, 90.0, 200.0, 9'000.0), kT0 + seconds{10});
    CHECK(wild.alt_m == 1'000.0);
}

TEST_CASE("deviation D28: turning through north is unwrapped", "[aircraft][cache]")
{
    // docs/upstream-deviations.md D28: 355 → 5 deg is a 10 deg turn, not −350
    const auto e = PlaneCache::extrapolate(plane("AA0001", kT0 + seconds{10}, 5.0),
                                           plane("AA0001", kT0, 355.0), kT0 + seconds{20});
    CHECK(e.track_deg == Approx(15.0));
}

TEST_CASE("the cache is safe to share between threads", "[aircraft][cache]")
{
    PlaneCache c;
    std::vector<std::jthread> writers;
    writers.reserve(4);
    for (int w = 0; w < 4; ++w)
        writers.emplace_back([&c, w] {
            for (int i = 0; i < 200; ++i)
                c.insertOrUpdateIfNewer(
                    plane("AA0" + std::to_string(100 + w * 10 + (i % 10)), kT0 + seconds{i}));
        });
    for (int i = 0; i < 50; ++i)
        (void)c.getAll(kT0 + seconds{200});
    writers.clear();
    CHECK(c.size() == 40);
    // each writer last touched its 10 hexes at i = 190…199; only i = 199 is kept
    CHECK(c.removeOlderThan(kT0 + seconds{199}) == 36);
}

TEST_CASE("the direction of travel comes from the last two positions", "[aircraft][cache]")
{
    PlaneCache c;
    PlaneInfo p = plane("4ca1f3", kT0);
    p.track_deg = 0.0; // the feed's track is ignored here
    c.insertOrUpdateIfNewer(p);
    CHECK(c.headings().empty()); // one report: no direction yet

    PlaneInfo east = p;
    east.time += seconds{10};
    east.position = {.lat_deg = 50.0, .lon_deg = 11.02}; // about 1.4 km east
    c.insertOrUpdateIfNewer(east);
    const auto h = c.headings();
    REQUIRE(h.contains("4ca1f3"));
    CHECK(h.at("4ca1f3") == Approx(90.0).margin(0.1));

    // a report that barely moved keeps no direction
    PlaneInfo still = east;
    still.time += seconds{10};
    still.position.lon_deg += 1e-6;
    c.insertOrUpdateIfNewer(still);
    CHECK_FALSE(c.headings().contains("4ca1f3"));
}
