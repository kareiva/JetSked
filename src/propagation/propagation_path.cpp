// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/propagation/propagation_path.h"

#include "jetsked/core/propagation_math.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace jetsked::propagation {

// port of ScoutBase.Propagation/PropagationDatabase.cs:PropagationPathCreateFromLatLon
// (the loop over the elevation path; operation order kept for golden tests)
std::optional<EpsilonMin> epsilonMinFromProfile(std::span<const double> elevation_m, const ProfileParams &p,
                                                const std::stop_token &stop)
{
    if (elevation_m.empty() || !(p.step_m > 0.0))
        return std::nullopt;
    double eps1_min = std::numeric_limits<double>::lowest(); // upstream double.MinValue
    double eps2_min = std::numeric_limits<double>::lowest();
    const auto count = elevation_m.size();
    const double nf = p.near_field_m / 1000.0;
    for (std::size_t i = 0; i < count; ++i) {
        if ((i & 0x3FFU) == 0 && stop.stop_requested())
            return std::nullopt;
        const double dist1 = static_cast<double>(i) * p.step_m / 1000.0;
        const double dist2 = static_cast<double>(count - i - 1) * p.step_m / 1000.0;
        const double f1c1 = f1RadiusM(p.qrg_ghz, dist1, dist2) * p.f1_clearance;
        const double f1c2 = f1RadiusM(p.qrg_ghz, dist2, dist1) * p.f1_clearance;
        const double eps1 =
            epsilonFromHeights(p.h1_m, dist1 > nf ? dist1 : nf, elevation_m[i] + f1c1, p.radius_km);
        const double eps2 =
            epsilonFromHeights(p.h2_m, dist2 > nf ? dist2 : nf, elevation_m[i] + f1c2, p.radius_km);
        // NaN (a one-sample profile has no Fresnel zone) never wins, as upstream
        if (eps1 > eps1_min)
            eps1_min = eps1;
        if (eps2 > eps2_min)
            eps2_min = eps2;
    }
    return EpsilonMin{.eps1_min_rad = eps1_min, .eps2_min_rad = eps2_min};
}

PropagationPath::PropagationPath(const Endpoints &ends, const Settings &settings, EpsilonMin eps,
                                 std::optional<double> local_obstruction_rad, bool valid)
    : m_ends(ends), m_settings(settings), m_eps(eps), m_obstruction(local_obstruction_rad), m_valid(valid)
{}

bool PropagationPath::isLocallyObstructed() const noexcept
{
    return m_obstruction && m_eps.eps1_min_rad < *m_obstruction;
}

double PropagationPath::eps1Effective() const noexcept
{
    // "check against local obstruction, if any" (upstream: Math.Max(Eps1_Min, LocalObstruction))
    return m_obstruction ? std::max(m_eps.eps1_min_rad, *m_obstruction) : m_eps.eps1_min_rad;
}

double PropagationPath::bearing12Deg() const noexcept
{
    return geo::bearingDeg(m_ends.p1, m_ends.p2);
}

double PropagationPath::bearing21Deg() const noexcept
{
    return geo::bearingDeg(m_ends.p2, m_ends.p1);
}

double PropagationPath::distanceKm() const noexcept
{
    return geo::distanceKm(m_ends.p1, m_ends.p2);
}

geo::GeoPoint PropagationPath::midPoint() const noexcept
{
    return geo::midPoint(m_ends.p1, m_ends.p2);
}

// port of ScoutBase.Propagation/PropagationPath.cs:GetInfoPoint
InfoPoint PropagationPath::infoPoint(double dist_km, Quirks quirks) const
{
    const double distance = distanceKm();
    const double r = m_settings.radius_km;
    const double f1_d1 = quirks == Quirks::Upstream ? distance : dist_km; // D20
    return InfoPoint{
        .position = geo::destinationPoint(m_ends.p1, bearing12Deg(), dist_km),
        .dist_km = dist_km,
        .h1_m = heightFromEpsilon(m_ends.h1_m, dist_km, eps1Effective(), r),
        .h2_m = heightFromEpsilon(m_ends.h2_m, distance - dist_km, m_eps.eps2_min_rad, r),
        .f1_m = f1RadiusM(m_settings.qrg_ghz, f1_d1, distance - dist_km),
    };
}

// port of ScoutBase.Propagation/PropagationPath.cs:GetInfoPoints
std::vector<InfoPoint> PropagationPath::infoPoints(Quirks quirks) const
{
    std::vector<InfoPoint> out;
    if (!(m_settings.step_m > 0.0))
        return out; // upstream returns null
    const double distance = distanceKm();
    const auto whole = static_cast<int>(distance); // upstream: (int)Distance + 2 points, at 0, 1, 2, ... km
    out.reserve(static_cast<std::size_t>(whole) + 2);
    for (int i = 0; i <= whole; ++i)
        out.push_back(infoPoint(i, quirks));
    if (quirks == Quirks::Upstream)
        out.push_back(infoPoint(whole + 1, quirks)); // beyond station 2
    else if (distance > whole)
        out.push_back(infoPoint(distance, quirks)); // D22: end at station 2
    return out;
}

// port of ScoutBase.Propagation/PropagationPath.cs:GetIntersectionPoint
std::optional<Intersection> PropagationPath::intersection(const geo::GeoPoint &from, double bearing_deg,
                                                          double max_distance_km, Quirks quirks) const
{
    const auto p = geo::intersectionPoint(m_ends.p1, bearing12Deg(), from, bearing_deg);
    if (!p)
        return std::nullopt;
    const double dist1 = geo::distanceKm(m_ends.p1, *p);
    const double dist2 = geo::distanceKm(m_ends.p2, *p);
    const double r = m_settings.radius_km;
    const double min_h = std::max(heightFromEpsilon(m_ends.h1_m, dist1, eps1Effective(), r),
                                  heightFromEpsilon(m_ends.h2_m, dist2, m_eps.eps2_min_rad, r));
    const double qrb = geo::distanceKm(*p, from);
    const Intersection result{
        .position = *p, .qrb_km = qrb, .min_h_m = min_h, .dist1_km = dist1, .dist2_km = dist2};
    if (max_distance_km < 0)
        return result;
    if (max_distance_km == 0 && qrb > distanceKm() / 2)
        return std::nullopt;
    if (max_distance_km > 0) {
        const bool reject = quirks == Quirks::Upstream ? qrb < max_distance_km : qrb > max_distance_km; // D21
        if (reject)
            return std::nullopt;
    }
    return result;
}

} // namespace jetsked::propagation
