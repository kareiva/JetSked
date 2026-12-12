// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Port of ScoutBase.Core/LatLon.cs. The arithmetic follows upstream step by
// step (including its operation order) so golden values match to ~1e-12.
// C#'s `%` on doubles is fmod (the result takes the sign of the dividend),
// which is what std::fmod does too.

#include "jetsked/core/geo.h"

#include <cmath>
#include <numbers>

namespace jetsked::geo {

namespace {
constexpr double kPi = std::numbers::pi;

// Upstream writes `x / 180 * Math.PI`; keep that operation order.
constexpr double rad(double deg) noexcept
{
    return deg / 180 * kPi;
}
} // namespace

bool isValid(const GeoPoint &p) noexcept
{
    return p.lat_deg >= -90.0 && p.lat_deg <= 90.0 && p.lon_deg >= -180.0 && p.lon_deg <= 180.0;
}

// port of ScoutBase.Core/LatLon.cs:Distance(double, double, double, double)
double distanceKm(const GeoPoint &from, const GeoPoint &to) noexcept
{
    const double dLat = from.lat_deg - to.lat_deg;
    const double dLon = from.lon_deg - to.lon_deg;
    const double a = std::sin(dLat / 180 * kPi / 2) * std::sin(dLat / 180 * kPi / 2) +
                     std::sin(dLon / 180 * kPi / 2) * std::sin(dLon / 180 * kPi / 2) *
                         std::cos(rad(from.lat_deg)) * std::cos(rad(to.lat_deg));
    return kEarthRadiusKm * 2 * std::atan2(std::sqrt(a), std::sqrt(1 - a));
}

// port of ScoutBase.Core/LatLon.cs:Bearing(double, double, double, double)
double bearingDeg(const GeoPoint &from, const GeoPoint &to) noexcept
{
    const double dLon = to.lon_deg - from.lon_deg;
    const double y = std::sin(rad(dLon)) * std::cos(rad(to.lat_deg));
    const double x = std::cos(rad(from.lat_deg)) * std::sin(rad(to.lat_deg)) -
                     std::sin(rad(from.lat_deg)) * std::cos(rad(to.lat_deg)) * std::cos(rad(dLon));
    return std::fmod(std::atan2(y, x) / kPi * 180 + 360, 360);
}

// port of ScoutBase.Core/LatLon.cs:MidPoint
GeoPoint midPoint(const GeoPoint &a, const GeoPoint &b) noexcept
{
    const double aslondiff = a.lon_deg - b.lon_deg;
    const double bx = std::cos(rad(b.lat_deg)) * std::cos(rad(-aslondiff));
    const double by = std::cos(rad(b.lat_deg)) * std::sin(rad(-aslondiff));
    const double latm =
        std::atan2(std::sin(rad(a.lat_deg)) + std::sin(rad(b.lat_deg)),
                   std::sqrt((std::cos(rad(a.lat_deg)) + bx) * (std::cos(rad(a.lat_deg)) + bx) + by * by)) /
        kPi * 180;
    const double lonm = a.lon_deg + std::atan2(by, std::cos(rad(a.lat_deg)) + bx) / kPi * 180;
    return {.lat_deg = latm, .lon_deg = lonm};
}

// port of ScoutBase.Core/LatLon.cs:DestinationPoint
GeoPoint destinationPoint(const GeoPoint &from, double bearing_deg, double dist_km) noexcept
{
    const double R = kEarthRadiusKm;
    const double lat =
        std::asin(std::sin(rad(from.lat_deg)) * std::cos(dist_km / R) +
                  std::cos(rad(from.lat_deg)) * std::sin(dist_km / R) * std::cos(rad(bearing_deg)));
    const double lon =
        rad(from.lon_deg) +
        std::atan2(std::sin(rad(bearing_deg)) * std::sin(dist_km / R) * std::cos(rad(from.lat_deg)),
                   std::cos(dist_km / R) - std::sin(rad(from.lat_deg)) * std::sin(lat));
    return {.lat_deg = lat / kPi * 180, .lon_deg = lon / kPi * 180};
}

// port of ScoutBase.Core/LatLon.cs:IntersectionPoint
std::optional<GeoPoint> intersectionPoint(const GeoPoint &p1, double bearing1_deg, const GeoPoint &p2,
                                          double bearing2_deg) noexcept
{
    const double mylat = p1.lat_deg;
    const double mylon = p1.lon_deg;
    const double lat = p2.lat_deg;
    const double lon = p2.lon_deg;

    const double dLat = lat - mylat;
    const double dLon = lon - mylon;
    const double brng13 = bearing1_deg / 180 * kPi;
    const double brng23 = bearing2_deg / 180 * kPi;
    const double dist12 =
        2 * std::asin(std::sqrt(std::sin(dLat / 2 / 180 * kPi) * std::sin(dLat / 2 / 180 * kPi) +
                                std::cos(rad(mylat)) * std::cos(rad(lat)) * std::sin(dLon / 2 / 180 * kPi) *
                                    std::sin(dLon / 2 / 180 * kPi)));
    if (dist12 == 0)
        return std::nullopt;

    // initial/final bearings between the points
    double brngA = std::acos((std::sin(rad(lat)) - std::sin(rad(mylat)) * std::cos(dist12)) /
                             (std::sin(dist12) * std::cos(rad(mylat))));
    if (std::isnan(brngA)) // protect against rounding
        brngA = 0;
    const double brngB = std::acos((std::sin(rad(mylat)) - std::sin(rad(lat)) * std::cos(dist12)) /
                                   (std::sin(dist12) * std::cos(rad(lat))));
    double brng12 = 0;
    double brng21 = 0;
    if (std::sin(lon / 180 * kPi - mylon / 180 * kPi) > 0) {
        brng12 = brngA;
        brng21 = 2 * kPi - brngB;
    } else {
        brng12 = 2 * kPi - brngA;
        brng21 = brngB;
    }
    const double alpha1 = std::fmod(brng13 - brng12 + kPi, 2 * kPi) - kPi; // angle 2-1-3
    const double alpha2 = std::fmod(brng21 - brng23 + kPi, 2 * kPi) - kPi; // angle 1-2-3

    if (std::sin(alpha1) == 0 && std::sin(alpha2) == 0)
        return std::nullopt; // infinite intersections
    if (std::sin(alpha1) * std::sin(alpha2) < 0)
        return std::nullopt; // ambiguous intersection

    const double alpha3 = std::acos(-std::cos(alpha1) * std::cos(alpha2) +
                                    std::sin(alpha1) * std::sin(alpha2) * std::cos(dist12));
    const double dist13 = std::atan2(std::sin(dist12) * std::sin(alpha1) * std::sin(alpha2),
                                     std::cos(alpha2) + std::cos(alpha1) * std::cos(alpha3));
    const double lat3 = std::asin(std::sin(rad(mylat)) * std::cos(dist13) +
                                  std::cos(rad(mylat)) * std::sin(dist13) * std::cos(brng13));
    const double dLon13 = std::atan2(std::sin(brng13) * std::sin(dist13) * std::cos(rad(mylat)),
                                     std::cos(dist13) - std::sin(rad(mylat)) * std::sin(lat3));
    double lon3 = mylon / 180 * kPi + dLon13;
    lon3 = std::fmod(lon3 + 3 * kPi, 2 * kPi) - kPi; // normalise to -180..+180

    return GeoPoint{.lat_deg = lat3 / kPi * 180, .lon_deg = lon3 / kPi * 180};
}

} // namespace jetsked::geo
