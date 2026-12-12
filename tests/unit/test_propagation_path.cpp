// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/core/geo.h"
#include "jetsked/core/propagation_math.h"
#include "jetsked/propagation/propagation_path.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <stop_token>
#include <vector>

using namespace jetsked::propagation;
using Catch::Approx;
using jetsked::geo::GeoPoint;

namespace {

constexpr double kRadius = 6371.0 * 4.0 / 3.0;

ProfileParams params(double f1_clearance = 0.0, double near_field_m = 0.0)
{
    return {.h1_m = 10.0,
            .h2_m = 10.0,
            .qrg_ghz = 0.144,
            .radius_km = kRadius,
            .f1_clearance = f1_clearance,
            .step_m = 1000.0,
            .near_field_m = near_field_m};
}

/// 100 km of sea with one 500 m peak in the middle.
std::vector<double> peakProfile()
{
    std::vector<double> p(101, 0.0);
    p[50] = 500.0;
    return p;
}

PropagationPath vilniusBerlin(std::optional<double> obstruction = std::nullopt)
{
    const PropagationPath::Endpoints ends{.p1 = {.lat_deg = 54.6872, .lon_deg = 25.2797},
                                          .h1_m = 150.0,
                                          .p2 = {.lat_deg = 52.5200, .lon_deg = 13.4050},
                                          .h2_m = 60.0};
    const PropagationPath::Settings s{
        .qrg_ghz = 0.144, .radius_km = kRadius, .f1_clearance = 0.2, .step_m = 90.0};
    return {ends, s, EpsilonMin{.eps1_min_rad = 0.002, .eps2_min_rad = 0.003}, obstruction};
}

} // namespace

TEST_CASE("eps min is set by the highest obstacle", "[propagation][path]")
{
    const auto eps = epsilonMinFromProfile(peakProfile(), params());
    REQUIRE(eps);
    CHECK(eps->eps1_min_rad == Approx(epsilonFromHeights(10.0, 50.0, 500.0, kRadius)));
    CHECK(eps->eps2_min_rad == Approx(eps->eps1_min_rad)); // symmetric path
    CHECK(eps->eps1_min_rad > 0.0);
}

TEST_CASE("Fresnel clearance raises eps min", "[propagation][path]")
{
    // Without suppression the Fresnel zone of the sea next to the station is
    // steepest (27 m at 1 km); mask the first 20 km so the peak decides.
    const auto near = epsilonMinFromProfile(peakProfile(), params(0.6));
    REQUIRE(near);
    CHECK(near->eps1_min_rad ==
          Approx(epsilonFromHeights(10.0, 1.0, f1RadiusM(0.144, 1.0, 99.0) * 0.6, kRadius)));

    const auto eps = epsilonMinFromProfile(peakProfile(), params(0.6, 20000.0));
    REQUIRE(eps);
    const double f1 = f1RadiusM(0.144, 50.0, 50.0) * 0.6;
    CHECK(eps->eps1_min_rad == Approx(epsilonFromHeights(10.0, 50.0, 500.0 + f1, kRadius)));
    const auto bare = epsilonMinFromProfile(peakProfile(), params(0.0, 20000.0));
    REQUIRE(bare);
    CHECK(eps->eps1_min_rad > bare->eps1_min_rad);
}

TEST_CASE("near-field suppression evaluates close obstacles further out", "[propagation][path]")
{
    std::vector<double> p(101, 0.0);
    p[1] = 300.0; // 1 km from station 1
    const auto plain = epsilonMinFromProfile(p, params());
    const auto suppressed = epsilonMinFromProfile(p, params(0.0, 5000.0));
    REQUIRE(plain);
    REQUIRE(suppressed);
    CHECK(plain->eps1_min_rad == Approx(epsilonFromHeights(10.0, 1.0, 300.0, kRadius)));
    CHECK(suppressed->eps1_min_rad == Approx(epsilonFromHeights(10.0, 5.0, 300.0, kRadius)));
    CHECK(suppressed->eps1_min_rad < plain->eps1_min_rad);
}

TEST_CASE("degenerate profiles", "[propagation][path]")
{
    CHECK_FALSE(epsilonMinFromProfile({}, params()));
    ProfileParams zero = params();
    zero.step_m = 0.0;
    CHECK_FALSE(epsilonMinFromProfile(peakProfile(), zero));

    const std::stop_source stop;
    stop.request_stop();
    CHECK_FALSE(epsilonMinFromProfile(peakProfile(), params(), stop.get_token()));

    // One sample has no Fresnel zone (NaN), so nothing beats the start value,
    // as upstream (double.MinValue).
    const std::vector<double> one{100.0};
    const auto eps = epsilonMinFromProfile(one, params(0.6));
    REQUIRE(eps);
    CHECK(eps->eps1_min_rad == std::numeric_limits<double>::lowest());
}

TEST_CASE("info points", "[propagation][path]")
{
    const PropagationPath path = vilniusBerlin();
    const double d = path.distanceKm();
    CHECK(d == Approx(818.5495).epsilon(1e-6));
    CHECK(path.midPoint() == jetsked::geo::midPoint(path.endpoints().p1, path.endpoints().p2));

    const InfoPoint start = path.infoPoint(0.0);
    CHECK(start.h1_m == Approx(150.0));
    CHECK(start.position.lat_deg == Approx(54.6872));
    const InfoPoint end = path.infoPoint(d);
    CHECK(end.h2_m == Approx(60.0));
    CHECK(end.position.lat_deg == Approx(52.52).epsilon(1e-6));

    const InfoPoint mid = path.infoPoint(400.0);
    CHECK(mid.h1_m == Approx(heightFromEpsilon(150.0, 400.0, 0.002, kRadius)));
    CHECK(mid.h2_m == Approx(heightFromEpsilon(60.0, d - 400.0, 0.003, kRadius)));
    CHECK(mid.f1_m == Approx(f1RadiusM(0.144, 400.0, d - 400.0)));
}

TEST_CASE("deviation D20: info point Fresnel radius uses the distance from station 1", "[propagation][path]")
{
    // docs/upstream-deviations.md D20
    const PropagationPath path = vilniusBerlin();
    const double d = path.distanceKm();
    CHECK(path.infoPoint(100.0, Quirks::Upstream).f1_m == Approx(f1RadiusM(0.144, d, d - 100.0)));
    CHECK(path.infoPoint(100.0).f1_m == Approx(f1RadiusM(0.144, 100.0, d - 100.0)));
}

TEST_CASE("deviation D22: info points end at station 2", "[propagation][path]")
{
    // docs/upstream-deviations.md D22
    const PropagationPath path = vilniusBerlin();
    const double d = path.distanceKm();
    const auto fixed = path.infoPoints();
    const auto upstream = path.infoPoints(Quirks::Upstream);
    REQUIRE(fixed.size() == static_cast<std::size_t>(d) + 2);
    REQUIRE(upstream.size() == fixed.size());
    CHECK(fixed[100].dist_km == 100.0);
    CHECK(fixed.back().dist_km == d);
    CHECK(upstream.back().dist_km == std::floor(d) + 1.0); // beyond station 2
}

TEST_CASE("local obstruction limits station 1", "[propagation][path]")
{
    CHECK_FALSE(vilniusBerlin().isLocallyObstructed());
    CHECK_FALSE(vilniusBerlin(0.001).isLocallyObstructed());
    const PropagationPath blocked = vilniusBerlin(0.01);
    CHECK(blocked.isLocallyObstructed());
    CHECK(blocked.infoPoint(400.0).h1_m == Approx(heightFromEpsilon(150.0, 400.0, 0.01, kRadius)));
    CHECK(blocked.infoPoint(400.0).h2_m == Approx(vilniusBerlin().infoPoint(400.0).h2_m));
}

TEST_CASE("intersection with the path", "[propagation][path]")
{
    const PropagationPath path = vilniusBerlin();
    // A plane 20 km south of the mid point, flying north, crosses the path.
    const GeoPoint mid = path.midPoint();
    const GeoPoint plane = jetsked::geo::destinationPoint(mid, 180.0, 20.0);
    const auto x = path.intersection(plane, 0.0, 0.0);
    REQUIRE(x);
    CHECK(x->qrb_km == Approx(20.0).epsilon(0.02));
    CHECK(x->dist1_km + x->dist2_km == Approx(path.distanceKm()).epsilon(1e-4));
    const InfoPoint there = path.infoPoint(x->dist1_km);
    CHECK(x->min_h_m == Approx(std::max(there.h1_m, there.h2_m)).epsilon(1e-3));

    CHECK(path.intersection(plane, 0.0, -1.0)); // < 0: always
    // == 0: rejected when farther than half the path
    const GeoPoint far = jetsked::geo::destinationPoint(mid, 180.0, 500.0);
    CHECK_FALSE(path.intersection(far, 0.0, 0.0));
    CHECK(path.intersection(far, 0.0, -1.0));
}

TEST_CASE("deviation D21: a positive max distance keeps near crossings", "[propagation][path]")
{
    // docs/upstream-deviations.md D21
    const PropagationPath path = vilniusBerlin();
    const GeoPoint plane = jetsked::geo::destinationPoint(path.midPoint(), 180.0, 5.0);
    CHECK(path.intersection(plane, 0.0, 10.0));
    CHECK_FALSE(path.intersection(plane, 0.0, 2.0));
    CHECK_FALSE(path.intersection(plane, 0.0, 10.0, Quirks::Upstream));
    CHECK(path.intersection(plane, 0.0, 2.0, Quirks::Upstream));
}
