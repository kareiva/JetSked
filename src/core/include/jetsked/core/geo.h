// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Spherical-earth geodesy. Port of ScoutBase.Core/LatLon.cs, whose formulas
// come from Chris Veness, "Calculate distance, bearing and more between
// latitude/longitude points" (movable-type.co.uk/scripts/latlong.html).
//
// Angles are in degrees and distances in km, as upstream; names carry the unit.

#include <optional>

namespace jetsked::geo {

/// Mean earth radius used by every upstream geodesy function [km].
inline constexpr double kEarthRadiusKm = 6371.0;

struct GeoPoint {
    double lat_deg = 0.0;
    double lon_deg = 0.0;

    bool operator==(const GeoPoint &) const = default;
};

struct GeoRect {
    double min_lat_deg = 0.0;
    double min_lon_deg = 0.0;
    double max_lat_deg = 0.0;
    double max_lon_deg = 0.0;

    bool operator==(const GeoRect &) const = default;
};

/// True if -90 <= lat <= 90 and -180 <= lon <= 180 (GeographicalPoint.Check).
[[nodiscard]] bool isValid(const GeoPoint &p) noexcept;

/// Great-circle distance (haversine) [km]. Port of LatLon.Distance.
[[nodiscard]] double distanceKm(const GeoPoint &from, const GeoPoint &to) noexcept;

/// Initial bearing from `from` to `to`, in [0, 360) degrees. Port of LatLon.Bearing.
[[nodiscard]] double bearingDeg(const GeoPoint &from, const GeoPoint &to) noexcept;

/// Spherical midpoint. Port of LatLon.MidPoint. The longitude is not normalised.
[[nodiscard]] GeoPoint midPoint(const GeoPoint &a, const GeoPoint &b) noexcept;

/// The point `dist_km` away from `from` along `bearing_deg`. Port of
/// LatLon.DestinationPoint. The longitude is not normalised.
[[nodiscard]] GeoPoint destinationPoint(const GeoPoint &from, double bearing_deg, double dist_km) noexcept;

/// Intersection of two great-circle tracks, each given by a point and a
/// bearing. Port of LatLon.IntersectionPoint. Returns nothing for identical
/// points, infinite intersections or an ambiguous intersection. The longitude
/// is normalised to [-180, 180).
[[nodiscard]] std::optional<GeoPoint> intersectionPoint(const GeoPoint &p1, double bearing1_deg,
                                                        const GeoPoint &p2, double bearing2_deg) noexcept;

} // namespace jetsked::geo
