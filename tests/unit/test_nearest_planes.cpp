// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Synthetic geometry: a 300 km path due east along 50° N, sea-level stations
// with 10 m antennas, eps min = 0 (flat terrain). Planes are placed relative
// to the path so each scoring branch is hit. Upstream goldens (G6) come later.

#include "jetsked/aircraft/nearest_planes.h"
#include "jetsked/core/geo.h"
#include "jetsked/core/propagation_math.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace jetsked;
using namespace jetsked::aircraft;
using Catch::Approx;
using jetsked::propagation::PropagationPath;
using jetsked::propagation::Quirks;
using std::chrono::seconds;

namespace {

constexpr double kRadius = 6371.0 * 1.33;
constexpr std::chrono::system_clock::time_point kT0{seconds{1'800'000'000}};
const geo::GeoPoint kP1{.lat_deg = 50.0, .lon_deg = 10.0};
const geo::GeoPoint kP2 = geo::destinationPoint(kP1, 90.0, 300.0);

PropagationPath path()
{
    return PropagationPath({.p1 = kP1, .h1_m = 10.0, .p2 = kP2, .h2_m = 10.0},
                           {.qrg_ghz = 0.144, .radius_km = kRadius, .f1_clearance = 0.6, .step_m = 1000.0},
                           {.eps1_min_rad = 0.0, .eps2_min_rad = 0.0}, std::nullopt, true);
}

/// min_H at the path's mid point (150 km from both stations, eps 0).
double midMinH()
{
    return propagation::heightFromEpsilon(10.0, 150.0, 0.0, kRadius);
}

/// A plane \p off_km north (negative: south) of the path's point \p along_km from station 1.
PlaneInfo plane(const char *hex, double along_km, double off_km, double track, double alt_m,
                double speed = 220.0)
{
    const PropagationPath p = path();
    const geo::GeoPoint on = geo::destinationPoint(kP1, p.bearing12Deg(), along_km);
    PlaneInfo pl;
    pl.time = kT0;
    pl.hex = hex;
    pl.call = std::string("XX") + hex;
    pl.position =
        off_km >= 0 ? geo::destinationPoint(on, 0.0, off_km) : geo::destinationPoint(on, 180.0, -off_km);
    pl.track_deg = track;
    pl.alt_m = alt_m;
    pl.speed_mps = speed;
    return pl;
}

const NearestPlane &find(const std::vector<NearestPlane> &v, const char *hex)
{
    const auto it = std::ranges::find_if(v, [&](const NearestPlane &n) { return n.plane.hex == hex; });
    REQUIRE(it != v.end());
    return *it;
}

} // namespace

TEST_CASE("min_H in this geometry", "[aircraft][nearest]")
{
    CHECK(midMinH() > 1'000.0);
    CHECK(midMinH() < 2'500.0);
}

TEST_CASE("nearest planes are scored", "[aircraft][nearest]")
{
    const double h = midMinH();
    const std::vector<PlaneInfo> planes{
        plane("A00100", 150.0, 3.0, 180.0, h + 2'000.0),   // over the path, high: 100
        plane("A00050", 150.0, -3.0, 0.0, h - 500.0),      // over the path, a bit low: 50 (D29)
        plane("A00000", 150.0, 2.0, 270.0, 300.0),         // over the path, far too low: 0
        plane("A00075", 150.0, 60.0, 180.0, h + 2'000.0),  // 60 km north, heading south: 75
        plane("A00F50", 150.0, -60.0, 0.0, h - 400.0),     // 60 km south, heading north, a bit low: 50
        plane("A0AWAY", 150.0, 60.0, 0.0, h + 2'000.0),    // 60 km north, flying away: 0
        plane("A0FAR0", 150.0, 500.0, 180.0, h + 2'000.0), // outside the search radius: skipped
    };
    const auto r = nearestPlanes(kT0, path(), planes);
    CHECK(r.size() == 6);
    const auto &p100 = find(r, "A00100");
    CHECK(p100.potential == 100);
    CHECK(p100.qrb_km == Approx(3.0).epsilon(0.02));
    CHECK(p100.alt_diff_m > 0.0);
    CHECK(p100.eps1_rad > 0.0);
    CHECK(p100.squint_rad == Approx(std::abs(p100.theta1_rad - p100.theta2_rad)));
    CHECK(p100.minutes == 0); // 3 km at 792 km/h
    CHECK(find(r, "A00050").potential == 50);
    CHECK(find(r, "A00000").potential == 0);
    const auto &p75 = find(r, "A00075");
    CHECK(p75.potential == 75);
    CHECK(p75.qrb_km == Approx(60.0).epsilon(0.02));
    CHECK(p75.minutes == static_cast<int>(p75.qrb_km / (220.0 * 3.6) * 60.0));
    CHECK(find(r, "A00F50").potential == 50);
    CHECK(find(r, "A0AWAY").potential == 0);
    CHECK_FALSE(find(r, "A0AWAY").crossing);
    CHECK_FALSE(find(r, "A0AWAY").minutes);
}

TEST_CASE("deviation D29: near planes a little low still count", "[aircraft][nearest]")
{
    // docs/upstream-deviations.md D29: upstream required AltDiff > +maxdelta
    const std::vector<PlaneInfo> planes{plane("A00050", 150.0, -3.0, 0.0, midMinH() - 500.0)};
    CHECK(nearestPlanes(kT0, path(), planes)[0].potential == 50);
    CHECK(nearestPlanes(kT0, path(), planes, {}, Quirks::Upstream)[0].potential == 0);
}

TEST_CASE("crossings outside the path do not count", "[aircraft][nearest]")
{
    // beyond station 2, heading away, and 40 km west of station 1 on the
    // path's extension
    const std::vector<PlaneInfo> planes{plane("A0BEYD", 340.0, 2.0, 90.0, 12'000.0),
                                        plane("A0BACK", -40.0, 2.0, 270.0, 12'000.0)};
    NearestParams params;
    params.max_radius_km = -1.0;
    for (const auto q : {Quirks::Fixed, Quirks::Upstream})
        for (const auto &n : nearestPlanes(kT0, path(), planes, params, q))
            CHECK(n.potential == 0);
}

TEST_CASE("deviation D28: positions are extrapolated before scoring", "[aircraft][nearest]")
{
    // docs/upstream-deviations.md D28. Reported 2 minutes ago, 27 km north,
    // heading south at 220 m/s: it is over the path now.
    PlaneInfo p = plane("A0LATE", 150.0, 27.0, 180.0, midMinH() + 2'000.0);
    p.time = kT0 - seconds{120};
    const std::vector<PlaneInfo> planes{p};
    const auto fixed = nearestPlanes(kT0, path(), planes);
    CHECK(fixed[0].potential == 100);
    CHECK(fixed[0].plane.time == kT0);
    CHECK(fixed[0].qrb_km < 2.0);
    const auto upstream = nearestPlanes(kT0, path(), planes, {}, Quirks::Upstream);
    CHECK(upstream[0].potential == 75); // still 27 km out
    CHECK(upstream[0].plane.time == p.time);
}

TEST_CASE("deviation D5: far planes take squint from their own crossing", "[aircraft][nearest]")
{
    // docs/upstream-deviations.md D5. Heading for the path at an angle, so
    // the nearest (right-angle) crossing differs from the one along the track.
    const std::vector<PlaneInfo> planes{plane("A0SQNT", 100.0, 60.0, 135.0, midMinH() + 3'000.0)};
    const auto fixed = nearestPlanes(kT0, path(), planes);
    const auto upstream = nearestPlanes(kT0, path(), planes, {}, Quirks::Upstream);
    REQUIRE(fixed[0].potential == 75);
    CHECK(fixed[0].squint_rad != Approx(upstream[0].squint_rad));
    CHECK(fixed[0].eps1_rad == Approx(upstream[0].eps1_rad));
}

TEST_CASE("an empty list gives no planes", "[aircraft][nearest]")
{
    CHECK(nearestPlanes(kT0, path(), {}).empty());
}
