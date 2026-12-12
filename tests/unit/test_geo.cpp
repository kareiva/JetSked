// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Hand-derived checks for the LatLon.cs port. Golden values from upstream
// (docs/golden-requests.md, G3) will be added on top of these.

#include "jetsked/core/geo.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <numbers>

using Catch::Approx;
using jetsked::geo::GeoPoint;
namespace geo = jetsked::geo;

namespace {
const GeoPoint kVilnius{.lat_deg = 54.6872, .lon_deg = 25.2797};
const GeoPoint kBerlin{.lat_deg = 52.52, .lon_deg = 13.405};
} // namespace

TEST_CASE("distance", "[core][geo]")
{
    // One degree of longitude on the equator is R·π/180.
    CHECK(geo::distanceKm({0, 0}, {0, 1}) == Approx(geo::kEarthRadiusKm * std::numbers::pi / 180));
    CHECK(geo::distanceKm({0, 0}, {1, 0}) == Approx(111.19492664455873));
    CHECK(geo::distanceKm(kVilnius, kVilnius) == 0.0);
    // Vilnius–Berlin, independently computed with the haversine formula.
    CHECK(geo::distanceKm(kVilnius, kBerlin) == Approx(818.5495461594388).epsilon(1e-12));
    CHECK(geo::distanceKm(kVilnius, kBerlin) == Approx(geo::distanceKm(kBerlin, kVilnius)));
    // Antipodes on the equator: half the circumference.
    CHECK(geo::distanceKm({0, 0}, {0, 180}) == Approx(geo::kEarthRadiusKm * std::numbers::pi));
}

TEST_CASE("bearing", "[core][geo]")
{
    CHECK(geo::bearingDeg({0, 0}, {1, 0}) == Approx(0.0).margin(1e-9));
    CHECK(geo::bearingDeg({0, 0}, {0, 1}) == Approx(90.0));
    CHECK(geo::bearingDeg({0, 0}, {-1, 0}) == Approx(180.0));
    CHECK(geo::bearingDeg({0, 0}, {0, -1}) == Approx(270.0));
    const double b = geo::bearingDeg(kVilnius, kBerlin);
    CHECK(b > 250.0);
    CHECK(b < 260.0);
}

TEST_CASE("midpoint", "[core][geo]")
{
    const GeoPoint m = geo::midPoint({0, 0}, {0, 10});
    CHECK(m.lat_deg == Approx(0.0).margin(1e-12));
    CHECK(m.lon_deg == Approx(5.0));
    const GeoPoint vb = geo::midPoint(kVilnius, kBerlin);
    CHECK(geo::distanceKm(kVilnius, vb) == Approx(geo::distanceKm(vb, kBerlin)).epsilon(1e-9));
}

TEST_CASE("destination point inverts distance and bearing", "[core][geo]")
{
    const double d = geo::distanceKm(kVilnius, kBerlin);
    const double b = geo::bearingDeg(kVilnius, kBerlin);
    const GeoPoint p = geo::destinationPoint(kVilnius, b, d);
    CHECK(p.lat_deg == Approx(kBerlin.lat_deg).epsilon(1e-9));
    CHECK(p.lon_deg == Approx(kBerlin.lon_deg).epsilon(1e-9));

    const GeoPoint same = geo::destinationPoint(kVilnius, 123.0, 0.0);
    CHECK(same.lat_deg == Approx(kVilnius.lat_deg));
    CHECK(same.lon_deg == Approx(kVilnius.lon_deg));
}

TEST_CASE("intersection of two tracks", "[core][geo]")
{
    // Eastbound along the equator meets southbound from (10N, 5E) at (0, 5E).
    const auto x = geo::intersectionPoint({0, 0}, 90.0, {10, 5}, 180.0);
    REQUIRE(x.has_value());
    CHECK(x->lat_deg == Approx(0.0).margin(1e-9));
    CHECK(x->lon_deg == Approx(5.0));

    // A plane crossing the Vilnius–Berlin path from the south.
    const GeoPoint plane{.lat_deg = 53.0, .lon_deg = 19.0};
    const auto c = geo::intersectionPoint(kVilnius, geo::bearingDeg(kVilnius, kBerlin), plane, 0.0);
    REQUIRE(c.has_value());
    CHECK(c->lon_deg == Approx(19.0).epsilon(1e-9));
    CHECK(c->lat_deg > 53.0);

    CHECK_FALSE(geo::intersectionPoint(kVilnius, 90.0, kVilnius, 0.0).has_value()); // identical points
    // One track heads north, the other south: they diverge (ambiguous).
    CHECK_FALSE(geo::intersectionPoint({0, 0}, 0.0, {0, 10}, 180.0).has_value());
    // Note: tracks on the same great circle are detected only when sin(alpha)
    // is exactly 0, as upstream; in floating point that rarely happens, so no
    // test asserts it.
}

TEST_CASE("coordinate range check", "[core][geo]")
{
    CHECK(geo::isValid({90, 180}));
    CHECK(geo::isValid({-90, -180}));
    CHECK_FALSE(geo::isValid({90.0001, 0}));
    CHECK_FALSE(geo::isValid({0, -180.0001}));
}
