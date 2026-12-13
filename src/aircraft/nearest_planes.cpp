// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/aircraft/nearest_planes.h"

#include "jetsked/core/geo.h"
#include "jetsked/core/propagation_math.h"

#include <array>
#include <cmath>
#include <limits>
#include <numbers>

namespace jetsked::aircraft {

namespace {

using propagation::epsilonFromHeights;
using propagation::Intersection;
using propagation::PropagationPath;
using propagation::Quirks;
using propagation::thetaFromHeights;

constexpr double kDegToRad = std::numbers::pi / 180.0;

std::optional<int> minutesTo(double qrb_km, double speed_mps)
{
    if (!(speed_mps > 0.0))
        return 0; // upstream sends 0 for a standing plane
    return static_cast<int>(qrb_km / (speed_mps * 3.6) * 60.0);
}

} // namespace

// port of AircraftDatabase.cs:GetNearestPlanes
std::vector<NearestPlane> nearestPlanes(std::chrono::system_clock::time_point at, const PropagationPath &path,
                                        std::span<const PlaneInfo> planes, const NearestParams &params,
                                        Quirks quirks)
{
    std::vector<NearestPlane> out;
    const bool upstream = quirks == Quirks::Upstream;
    double max_radius = params.max_radius_km;
    if (max_radius < 0.0)
        max_radius = std::numeric_limits<double>::max();
    else if (max_radius == 0.0)
        max_radius = path.distanceKm() / 2.0;
    const geo::GeoPoint mid = path.midPoint();
    const double length = path.distanceKm();
    const auto &ends = path.endpoints();
    const double r = path.settings().radius_km;
    const double b12 = path.bearing12Deg();
    // a crossing is found along the path from station 1, so only one beyond
    // station 2 needs rejecting
    const auto between = [length](const Intersection &i) { return i.dist1_km <= length; };

    for (const PlaneInfo &info : planes) {
        if (geo::distanceKm(mid, info.position) > max_radius)
            continue;
        NearestPlane n;
        // D28: extrapolate to `at` first; upstream kept the stale position
        n.plane = info;
        const double dt_h = std::chrono::duration<double, std::ratio<3600>>(at - info.time).count();
        const geo::GeoPoint moved =
            geo::destinationPoint(info.position, info.track_deg, info.speed_mps * 3.6 * dt_h);
        if (!upstream) {
            n.plane.position = moved;
            n.plane.time = at;
        }
        const geo::GeoPoint from = n.plane.position;
        const double alt = n.plane.alt_m;

        // four possible crossings: along the track, at right angles to the
        // path (left, then right if there is none), and against the track
        const auto i1 = path.intersection(from, n.plane.track_deg, 0.0, quirks);
        const auto i2 = path.intersection(from, b12 - 90.0, 0.0, quirks);
        std::optional<Intersection> i3;
        std::optional<Intersection> i4;
        if (!i2)
            i3 = path.intersection(from, b12 + 90.0, 0.0, quirks);
        if (!i1)
            i4 = path.intersection(from, n.plane.track_deg - 180.0, 0.0, quirks);
        const Intersection *imin = nullptr;
        for (const std::optional<Intersection> *c :
             std::array<const std::optional<Intersection> *, 4>{&i1, &i2, &i3, &i4})
            if (*c && (!imin || (*c)->qrb_km < imin->qrb_km))
                imin = &**c;

        if (imin && imin->qrb_km <= params.max_dist_km && between(*imin)) {
            // near the path
            n.crossing = imin->position;
            n.qrb_km = imin->qrb_km;
            n.min_h_m = imin->min_h_m;
            n.alt_diff_m = alt - imin->min_h_m;
            double ca = geo::bearingDeg(imin->position, ends.p2) - n.plane.track_deg;
            if (ca < 0.0)
                ca += 360.0;
            if (ca > 180.0 && ca < 360.0)
                ca = 360.0 - ca;
            n.angle_rad = ca * kDegToRad;
            n.eps1_rad = epsilonFromHeights(ends.h1_m, imin->dist1_km, alt, r);
            n.eps2_rad = epsilonFromHeights(ends.h2_m, imin->dist2_km, alt, r);
            n.theta1_rad = thetaFromHeights(ends.h1_m, imin->dist1_km, alt, r);
            n.theta2_rad = thetaFromHeights(ends.h2_m, imin->dist2_km, alt, r);
            n.squint_rad = std::abs(n.theta1_rad - n.theta2_rad);
            const double delta = upstream ? params.max_delta_m : -params.max_delta_m; // D29
            if (n.alt_diff_m > 0.0)
                n.potential = 100;
            else if (imin->min_h_m <= params.max_alt_m && n.alt_diff_m > delta)
                n.potential = 50;
        } else if (i1 && i1->min_h_m <= params.max_alt_m && between(*i1)) {
            // far from the path, but heading for it
            const Intersection &s = upstream && imin ? *imin : *i1; // D5
            n.crossing = i1->position;
            n.qrb_km = i1->qrb_km;
            n.min_h_m = i1->min_h_m;
            n.alt_diff_m = alt - i1->min_h_m;
            n.eps1_rad = epsilonFromHeights(ends.h1_m, i1->dist1_km, alt, r);
            n.eps2_rad = epsilonFromHeights(ends.h2_m, i1->dist2_km, alt, r);
            n.squint_rad = std::abs(thetaFromHeights(ends.h1_m, s.dist1_km, alt, r) -
                                    thetaFromHeights(ends.h2_m, s.dist2_km, alt, r));
            if (n.alt_diff_m > 0.0)
                n.potential = 75;
            else if (n.alt_diff_m > -params.max_delta_m)
                n.potential = 50;
        }
        if (n.crossing)
            n.minutes = minutesTo(n.qrb_km, n.plane.speed_mps);
        out.push_back(std::move(n));
    }
    return out;
}

} // namespace jetsked::aircraft
