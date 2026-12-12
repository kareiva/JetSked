// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/elevation/elevation_path.h"

#include <QString>

#include <algorithm>
#include <cmath>

namespace jetsked::elevation {

namespace {

/// LatLon.DestinationPoint does not normalise the longitude; a path across the
/// antimeridian would ask for tiles east of 180°. Upstream then found no tile
/// and invalidated the path; JetSked wraps the longitude (deviation D17).
geo::GeoPoint normalised(geo::GeoPoint p) noexcept
{
    double lon = std::fmod(p.lon_deg + 180.0, 360.0);
    if (lon < 0.0)
        lon += 360.0;
    p.lon_deg = lon - 180.0;
    if (p.lon_deg >= 180.0) // fmod rounding
        p.lon_deg = -180.0;
    return p;
}

bool finitePoint(const geo::GeoPoint &p) noexcept
{
    return std::isfinite(p.lat_deg) && std::isfinite(p.lon_deg) && geo::isValid(p);
}

/// Upper bound on the sample count: 20 000 km at 1 m is far beyond any real
/// path; anything larger is a unit mistake by the caller.
constexpr double kMaxSamples = 2.0e7;

} // namespace

geo::GeoPoint ElevationPath::samplePoint(std::size_t i) const noexcept
{
    return normalised(geo::destinationPoint(p1, bearing12Deg(), sampleDistanceKm(i)));
}

// port of ScoutBase.Elevation/ElevationPath.cs:GetInfoPoints
std::vector<double> ElevationPath::infoPoints() const
{
    std::vector<double> out;
    if (elevation_m.empty() || !(step_width_m > 0.0) || step_width_m > 1000.0)
        return out;
    const double dist_km = distanceKm();
    const auto info_count = static_cast<std::size_t>(dist_km) + 1;
    const auto n = static_cast<double>(count());
    out.reserve(info_count);
    for (std::size_t i = 0; i < info_count; ++i) {
        // Upstream indexes Path[(int)(i · Count / Distance)], which runs past the
        // end when Distance is a whole number of km and is NaN for a zero-length
        // path (deviation D18). Clamp to the last sample instead.
        const double idx = dist_km > 0.0 ? static_cast<double>(i) * n / dist_km : 0.0;
        const std::size_t k = std::min(static_cast<std::size_t>(idx), count() - 1);
        out.push_back(elevation_m[k]);
    }
    return out;
}

// port of ScoutBase.Elevation/ElevationPath.cs:ElevationPathDesignator(lat1, lon1, lat2, lon2, stepwidth)
std::size_t elevationPathSampleCount(double dist_km, double step_width_m) noexcept
{
    if (!std::isfinite(dist_km) || dist_km < 0.0 || !std::isfinite(step_width_m) || step_width_m <= 0.0)
        return 0;
    const double n = dist_km * 1000.0 / step_width_m;
    if (n >= kMaxSamples)
        return 0;
    return static_cast<std::size_t>(n) + 1; // (int) truncates toward zero; n >= 0
}

// port of ScoutBase.Elevation/ElevationDatabase.cs:ElevationPathCreateFromLatLon
Result<ElevationPath> createElevationPath(const geo::GeoPoint &p1, const geo::GeoPoint &p2,
                                          double step_width_m, const ElevationFn &elevation,
                                          const std::stop_token &stop)
{
    if (!finitePoint(p1) || !finitePoint(p2))
        return fail(QStringLiteral("invalid elevation path end point"));
    ElevationPath ep{.p1 = p1, .p2 = p2, .step_width_m = step_width_m, .elevation_m = {}, .valid = true};
    const std::size_t count = elevationPathSampleCount(ep.distanceKm(), step_width_m);
    if (count == 0)
        return fail(QStringLiteral("invalid elevation path step width %1 m").arg(step_width_m));
    const double bearing_deg = ep.bearing12Deg();
    const double step_km = step_width_m / 1000.0;
    ep.elevation_m.reserve(count);
    double d_km = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        // Upstream accumulates d += stepwidth; kept for identical sample positions.
        const geo::GeoPoint gp = normalised(geo::destinationPoint(p1, bearing_deg, d_km));
        const ElevationSource::Sample s = elevation(gp);
        // Upstream sets missing values to 0; ElevationSource already answers 0
        // for open water and for missing tiles. A missing published tile makes
        // the path invalid (deviation D16).
        ep.elevation_m.push_back(std::isfinite(s.elevation_m) ? s.elevation_m : 0.0);
        ep.valid = ep.valid && s.complete;
        d_km += step_km;
        if (stop.stop_requested())
            return fail(QStringLiteral("elevation path cancelled"));
    }
    return ep;
}

// port of ScoutBase.Elevation/ElevationDatabase.cs:ElevationPathCreateFromBearing
Result<ElevationPath> createElevationPathFromBearing(const geo::GeoPoint &p1, double bearing_deg,
                                                     double dist_km, double step_width_m,
                                                     const ElevationFn &elevation,
                                                     const std::stop_token &stop)
{
    if (!std::isfinite(bearing_deg) || !std::isfinite(dist_km) || dist_km < 0.0)
        return fail(QStringLiteral("invalid elevation path bearing or distance"));
    const geo::GeoPoint p2 = normalised(geo::destinationPoint(p1, bearing_deg, dist_km));
    return createElevationPath(p1, p2, step_width_m, elevation, stop);
}

ElevationFn elevationFn(const ElevationSource &source)
{
    return [&source](const geo::GeoPoint &p) { return source.elevationAt(p); };
}

} // namespace jetsked::elevation
