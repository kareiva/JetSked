// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/core/geo.h"
#include "jetsked/core/propagation_math.h"
#include "jetsked/elevation/elevation_path.h"
#include "jetsked/elevation/local_obstruction.h"
#include "jetsked/propagation/path_builder.h"
#include "jetsked/propagation/propagation_cache.h"
#include "jetsked/propagation/propagation_horizon.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QTemporaryDir>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <stop_token>

using namespace jetsked::propagation;
using Catch::Approx;
using jetsked::elevation::ElevationFn;
using jetsked::elevation::ElevationSource;
using jetsked::geo::GeoPoint;

namespace {

constexpr double kRadius = 6371.0 * 4.0 / 3.0;
const GeoPoint kStation{.lat_deg = 54.0, .lon_deg = 25.0};
const GeoPoint kHill = jetsked::geo::destinationPoint(kStation, 0.0, 20.0); // 20 km north

/// Sea level everywhere except a 300 m cone 20 km north of the station.
/// \p calls counts the samples taken.
ElevationFn hillTerrain(std::atomic<int> *calls = nullptr, bool complete = true)
{
    return [calls, complete](const GeoPoint &p) {
        if (calls)
            ++*calls;
        const double r = jetsked::geo::distanceKm(p, kHill);
        return ElevationSource::Sample{.elevation_m = std::max(0.0, 300.0 - (60.0 * r)),
                                       .complete = complete};
    };
}

HorizonRequest request()
{
    return {.key = {.position = kStation,
                    .h_m = 20.0,
                    .dist_km = 50.0,
                    .qrg_ghz = 0.432,
                    .radius_km = kRadius,
                    .f1_clearance = 0.0,
                    .step_m = 1000.0},
            .near_field_m = 100.0};
}

PathRequest pathRequest()
{
    const GeoPoint dx = jetsked::geo::destinationPoint(kStation, 0.0, 60.0);
    return {.ends = {.p1 = kStation, .h1_m = 20.0, .p2 = dx, .h2_m = 20.0},
            .settings = {.qrg_ghz = 0.144, .radius_km = kRadius, .f1_clearance = 0.0, .step_m = 1000.0},
            .near_field_m = 100.0,
            .local_obstruction_rad = std::nullopt};
}

} // namespace

TEST_CASE("propagation paths from terrain", "[propagation][builder]")
{
    const PathRequest req = pathRequest();
    auto path = createPropagationPath(req, hillTerrain());
    REQUIRE(path);
    CHECK(path->isValid());

    // the same as the eps-min loop over the elevation path
    auto terrain = jetsked::elevation::createElevationPath(req.ends.p1, req.ends.p2, 1000.0, hillTerrain());
    REQUIRE(terrain);
    const auto eps = epsilonMinFromProfile(terrain->elevation_m, {.h1_m = 20.0,
                                                                  .h2_m = 20.0,
                                                                  .qrg_ghz = 0.144,
                                                                  .radius_km = kRadius,
                                                                  .f1_clearance = 0.0,
                                                                  .step_m = 1000.0,
                                                                  .near_field_m = 100.0});
    REQUIRE(eps);
    CHECK(path->epsilonMin().eps1_min_rad == eps->eps1_min_rad);
    // the hill top, 20 km away, limits station 1
    CHECK(path->epsilonMin().eps1_min_rad ==
          Approx(epsilonFromHeights(20.0, 20.0, 300.0, kRadius)).epsilon(1e-3));

    auto incomplete = createPropagationPath(req, hillTerrain(nullptr, false));
    REQUIRE(incomplete);
    CHECK_FALSE(incomplete->isValid());
}

TEST_CASE("the propagation cache saves the terrain walk", "[propagation][builder]")
{
    const QTemporaryDir tmp;
    auto cache = PropagationCache::open(tmp.filePath(QStringLiteral("glo90.db3")));
    REQUIRE(cache);
    std::atomic<int> calls{0};
    auto first = findOrCreatePropagationPath(&*cache, pathRequest(), hillTerrain(&calls));
    REQUIRE(first);
    CHECK(calls > 0);
    calls = 0;
    auto second = findOrCreatePropagationPath(&*cache, pathRequest(), hillTerrain(&calls));
    REQUIRE(second);
    CHECK(calls == 0);
    CHECK(second->epsilonMin().eps1_min_rad == first->epsilonMin().eps1_min_rad);

    // invalid paths are computed but not stored
    PathRequest other = pathRequest();
    other.settings.qrg_ghz = 0.432;
    REQUIRE(findOrCreatePropagationPath(&*cache, other, hillTerrain(nullptr, false)));
    CHECK(cache->pathCount().value() == 1);
}

TEST_CASE("the horizon sees the hill to the north", "[propagation][horizon]")
{
    auto h = createPropagationHorizon(request(), hillTerrain());
    REQUIRE(h);
    CHECK(h->isValid());
    const HorizonPoint &north = h->at(0.0);
    const HorizonPoint &south = h->at(180.0);
    CHECK(north.dist_km == Approx(20.0));
    CHECK(north.elv_m == Approx(300.0));
    CHECK(north.eps_min_rad == Approx(epsilonFromHeights(20.0, 20.0, 300.0, kRadius)));
    CHECK(north.eps_min_rad > 0.0);
    CHECK(south.elv_m == 0.0);
    CHECK(south.eps_min_rad < 0.0); // open sea: the horizon dips below 0
    CHECK(h->at(360.0) == h->at(0.0));
    CHECK(h->at(-90.0) == h->at(270.0));
    CHECK(h->at(359.7) == h->points()[359]);
}

TEST_CASE("deviation D24: horizon Fresnel zone ends at the bearing line's end", "[propagation][horizon]")
{
    // docs/upstream-deviations.md D24
    HorizonRequest req = request();
    req.key.f1_clearance = 0.6;
    auto fixed = createPropagationHorizon(req, hillTerrain());
    auto upstream = createPropagationHorizon(req, hillTerrain(), {}, {}, Quirks::Upstream);
    REQUIRE(fixed);
    REQUIRE(upstream);
    const double f1_fixed = f1RadiusM(0.432, 20.0, 30.0) * 0.6;
    const double f1_upstream = f1RadiusM(0.432, 20.0, 50.0) * 0.6;
    CHECK(fixed->at(0).eps_min_rad == Approx(epsilonFromHeights(20.0, 20.0, 300.0 + f1_fixed, kRadius)));
    CHECK(upstream->at(0).eps_min_rad ==
          Approx(epsilonFromHeights(20.0, 20.0, 300.0 + f1_upstream, kRadius)));
}

TEST_CASE("deviation D23: local obstructions are checked against the horizon", "[propagation][horizon]")
{
    // docs/upstream-deviations.md D23: upstream's loop never ran
    auto h = createPropagationHorizon(request(), hillTerrain());
    REQUIRE(h);
    jetsked::elevation::LocalObstruction low(kStation);
    REQUIRE(low.set(0, 100.0, 10.5));               // 0.5 m above a 10 m antenna, 100 m north: ~0.3 deg
    CHECK_FALSE(h->isLocallyObstructed(low, 10.0)); // the hill is higher (~0.73 deg)
    jetsked::elevation::LocalObstruction tree(kStation);
    REQUIRE(tree.set(90, 50.0, 20.0)); // east, over open sea
    CHECK(h->isLocallyObstructed(tree, 10.0));
    CHECK(h->effectiveEpsRad(90.0, &tree, 10.0) == Approx(std::atan(10.0 / 50.0)));
    CHECK(h->effectiveEpsRad(90.0, nullptr, 10.0) == h->at(90).eps_min_rad);
}

TEST_CASE("horizons round-trip through the cache", "[propagation][horizon]")
{
    const QTemporaryDir tmp;
    auto cache = PropagationCache::open(tmp.filePath(QStringLiteral("glo90.db3")));
    REQUIRE(cache);
    std::atomic<int> calls{0};
    int progress = 0;
    auto first = findOrCreatePropagationHorizon(&*cache, request(), hillTerrain(&calls), {},
                                                [&](int, const HorizonPoint &) { ++progress; });
    REQUIRE(first);
    CHECK(progress == 360);
    calls = 0;
    auto second = findOrCreatePropagationHorizon(&*cache, request(), hillTerrain(&calls));
    REQUIRE(second);
    CHECK(calls == 0);
    CHECK(second->points() == first->points());

    CHECK_FALSE(PropagationHorizon::fromBlob(request().key, "JSKH"));
    CHECK_FALSE(PropagationHorizon::fromBlob(request().key, first->toBlob().chopped(1)));
    CHECK_FALSE(PropagationHorizon::fromBlob(request().key, first->toBlob() + "x"));
}

TEST_CASE("horizon requests can be cancelled or rejected", "[propagation][horizon]")
{
    const std::stop_source stop;
    stop.request_stop();
    CHECK_FALSE(createPropagationHorizon(request(), hillTerrain(), stop.get_token()));
    HorizonRequest bad = request();
    bad.key.step_m = 0.0;
    CHECK_FALSE(createPropagationHorizon(bad, hillTerrain()));
    auto incomplete = createPropagationHorizon(request(), hillTerrain(nullptr, false));
    REQUIRE(incomplete);
    CHECK_FALSE(incomplete->isValid());
}
