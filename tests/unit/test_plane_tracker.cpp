// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// The tracked plane: its look from my station (hand-checked against the law
// of cosines over the effective earth) and what happens when it disappears.
// Synthetic planes only (XX calls, 0x8xxxxx hex).

#include "jetsked/aircraft/plane_tracker.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

using namespace jetsked;
using aircraft::PlaneTracker;
using Catch::Approx;
using std::chrono::seconds;

namespace {

constexpr PlaneTracker::Clock::time_point kT0{std::chrono::hours(500'000)};

PlaneInfo plane(const std::string &hex, geo::GeoPoint at, double alt_m,
                PlaneTracker::Clock::time_point time = kT0)
{
    PlaneInfo p;
    p.time = time;
    p.hex = hex;
    p.call = "XX" + hex.substr(2);
    p.position = at;
    p.alt_m = alt_m;
    p.track_deg = 0.0;
    p.speed_mps = 0.0; // stays put when extrapolated
    return p;
}

struct Recorder {
    std::vector<PlaneTracker::Event> events;
    void attach(PlaneTracker &t)
    {
        t.addListener([this](PlaneTracker::Event e, const PlaneTracker &) { events.push_back(e); });
    }
};

constexpr double kRadius43 = geo::kEarthRadiusKm * 4.0 / 3.0;

} // namespace

TEST_CASE("plane tracker: azimuth, elevation and distance from my station", "[aircraft][track]")
{
    const auto cache = std::make_shared<aircraft::PlaneCache>();
    // 1° north and 1° east of a station on the equator, both at 10 000 m
    cache->insertOrUpdateIfNewer(plane("800001", {.lat_deg = 1.0, .lon_deg = 0.0}, 10'000.0));
    cache->insertOrUpdateIfNewer(plane("800002", {.lat_deg = 0.0, .lon_deg = 1.0}, 10'000.0));
    PlaneTracker t(cache);
    t.setStation(track::Station{.position = {.lat_deg = 0.0, .lon_deg = 0.0}, .height_asl_m = 100.0},
                 kRadius43);

    REQUIRE(t.track("800001", kT0 + seconds(1)));
    REQUIRE(t.isTracking());
    REQUIRE(t.current());
    REQUIRE(t.current()->look);
    const auto &north = *t.current()->look;
    // d = 6371 km · π/180 = 111.195 km. With R = 6371·4/3 km, r1 = R + 0.1,
    // r2 = R + 10 and a = d/R: slant = sqrt(r1² + r2² − 2·r1·r2·cos a) =
    // 111.700 km and el = asin((r2·cos a − r1)/slant) = 4.7097°, close to the
    // flat-earth atan(9.9/111.195) − d/(2R) = 4.7128°.
    CHECK(north.azimuth_deg == Approx(0.0).margin(1e-9));
    CHECK(north.distance_km == Approx(111.19492664).epsilon(1e-9));
    CHECK(north.slant_range_km == Approx(111.69980331).epsilon(1e-8));
    CHECK(north.elevation_deg == Approx(4.70971161).epsilon(1e-7));
    CHECK(north.elevation_deg == Approx(4.7128).margin(0.01));

    REQUIRE(t.track("800002", kT0 + seconds(1)));
    const auto &east = *t.current()->look;
    CHECK(east.azimuth_deg == Approx(90.0).margin(1e-9));
    CHECK(east.distance_km == Approx(111.19492664).epsilon(1e-9));
    CHECK(east.elevation_deg == Approx(4.70971161).epsilon(1e-7));
}

TEST_CASE("plane tracker: a low plane beyond the horizon has a negative elevation", "[aircraft][track]")
{
    const auto cache = std::make_shared<aircraft::PlaneCache>();
    // 2° south, on the ground; station 10 m up; k = 1.5
    cache->insertOrUpdateIfNewer(plane("800003", {.lat_deg = 48.0, .lon_deg = 16.0}, 0.0));
    PlaneTracker t(cache);
    const double radius_km = geo::kEarthRadiusKm * 1.5;
    t.setStation(track::Station{.position = {.lat_deg = 50.0, .lon_deg = 16.0}, .height_asl_m = 10.0},
                 radius_km);
    REQUIRE(t.track("800003", kT0));
    const auto &l = *t.current()->look;
    CHECK(l.azimuth_deg == Approx(180.0).margin(1e-9));
    CHECK(l.distance_km == Approx(222.38985329).epsilon(1e-9));
    // asin((R·cos a − (R + 0.01)) / slant) = −0.66924°; the curvature alone
    // (−d/(2R)) is −0.66667°
    CHECK(l.elevation_deg == Approx(-0.66924292).epsilon(1e-6));
}

TEST_CASE("plane tracker: follows new reports and a new station", "[aircraft][track]")
{
    const auto cache = std::make_shared<aircraft::PlaneCache>();
    cache->insertOrUpdateIfNewer(plane("800004", {.lat_deg = 1.0, .lon_deg = 0.0}, 10'000.0));
    PlaneTracker t(cache);
    Recorder r;
    r.attach(t);

    // no station yet: the plane is tracked, without a look
    REQUIRE(t.track("800004", kT0));
    REQUIRE(t.current());
    CHECK_FALSE(t.current()->look);
    t.setStation(track::Station{.position = {.lat_deg = 0.0, .lon_deg = 0.0}, .height_asl_m = 100.0},
                 kRadius43);
    REQUIRE(t.current()->look);
    CHECK(t.current()->look->azimuth_deg == Approx(0.0).margin(1e-9));

    // a newer report moves it east of the station
    cache->insertOrUpdateIfNewer(
        plane("800004", {.lat_deg = 0.0, .lon_deg = 1.0}, 10'000.0, kT0 + seconds(5)));
    t.update(kT0 + seconds(5));
    CHECK(t.current()->plane.position.lon_deg == Approx(1.0));
    CHECK(t.current()->look->azimuth_deg == Approx(90.0).margin(1e-9));
    CHECK(t.current()->at == kT0 + seconds(5));
    CHECK(r.events == std::vector{PlaneTracker::Event::Started, PlaneTracker::Event::Updated,
                                  PlaneTracker::Event::Updated});
}

TEST_CASE("plane tracker: a plane removed from the cache is lost", "[aircraft][track]")
{
    const auto cache = std::make_shared<aircraft::PlaneCache>();
    cache->insertOrUpdateIfNewer(plane("800005", {.lat_deg = 1.0, .lon_deg = 0.0}, 9'000.0));
    PlaneTracker t(cache);
    Recorder r;
    r.attach(t);
    REQUIRE(t.track("800005", kT0));

    // e.g. its feed was switched off
    cache->remove("800005");
    t.update(kT0 + seconds(1));
    CHECK(t.state() == PlaneTracker::State::Lost);
    CHECK_FALSE(t.isTracking());
    CHECK(t.hex().empty());
    CHECK_FALSE(t.current());
    REQUIRE(t.lost());
    CHECK(t.lost()->plane.call == "XX0005");
    CHECK(r.events.back() == PlaneTracker::Event::Lost);

    // nothing more happens until something else is tracked
    const auto count = r.events.size();
    cache->insertOrUpdateIfNewer(
        plane("800005", {.lat_deg = 1.0, .lon_deg = 0.0}, 9'000.0, kT0 + seconds(2)));
    t.update(kT0 + seconds(2));
    CHECK(r.events.size() == count);
    CHECK(t.state() == PlaneTracker::State::Lost);

    // tracking it again forgets the loss
    REQUIRE(t.track("800005", kT0 + seconds(2)));
    CHECK(t.isTracking());
    CHECK_FALSE(t.lost());
}

TEST_CASE("plane tracker: no report within the position TTL is lost", "[aircraft][track]")
{
    const auto cache = std::make_shared<aircraft::PlaneCache>();
    cache->insertOrUpdateIfNewer(plane("800006", {.lat_deg = 1.0, .lon_deg = 0.0}, 9'000.0));
    PlaneTracker t(cache, seconds(60));
    REQUIRE(t.track("800006", kT0));
    t.update(kT0 + seconds(60)); // still within the TTL
    CHECK(t.isTracking());
    t.update(kT0 + seconds(61));
    CHECK(t.state() == PlaneTracker::State::Lost);
    REQUIRE(t.lost());
    CHECK(t.lost()->plane.hex == "800006");
}

TEST_CASE("plane tracker: unknown planes and stopping", "[aircraft][track]")
{
    const auto cache = std::make_shared<aircraft::PlaneCache>();
    cache->insertOrUpdateIfNewer(plane("800007", {.lat_deg = 1.0, .lon_deg = 0.0}, 9'000.0));
    PlaneTracker t(cache);
    Recorder r;
    r.attach(t);

    // a plane the cache does not have is not tracked; idle stays quiet
    CHECK_FALSE(t.track("8FFFFF", kT0));
    CHECK(t.state() == PlaneTracker::State::Idle);
    CHECK(r.events.empty());
    t.stop();
    CHECK(r.events.empty());

    REQUIRE(t.track("800007", kT0));
    t.stop();
    CHECK(t.state() == PlaneTracker::State::Idle);
    CHECK(t.hex().empty());
    CHECK_FALSE(t.current());
    CHECK(r.events == std::vector{PlaneTracker::Event::Started, PlaneTracker::Event::Stopped});

    // a lost plane is forgotten by stop()
    REQUIRE(t.track("800007", kT0));
    cache->clear();
    t.update(kT0);
    REQUIRE(t.lost());
    t.stop();
    CHECK(t.state() == PlaneTracker::State::Idle);
    CHECK_FALSE(t.lost());

    // a listener can be removed
    const auto other = std::make_shared<aircraft::PlaneCache>();
    other->insertOrUpdateIfNewer(plane("800008", {.lat_deg = 1.0, .lon_deg = 0.0}, 9'000.0));
    PlaneTracker u(other);
    int calls = 0;
    const auto id = u.addListener([&calls](PlaneTracker::Event, const PlaneTracker &) { ++calls; });
    REQUIRE(u.track("800008", kT0));
    u.removeListener(id);
    u.stop();
    CHECK(calls == 1);
}
