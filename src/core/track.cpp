// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/core/track.h"

#include "jetsked/core/propagation_math.h"

#include <cmath>
#include <numbers>

namespace jetsked::track {

namespace {

/// Dead reckoning: the target \p dt_s seconds later along a great circle.
geo::GeoPoint moved(const Target &t, double dt_s, double &alt_m) noexcept
{
    alt_m = t.alt_m + t.vspeed_mps.value_or(0.0) * dt_s;
    return geo::destinationPoint(t.position, t.track_deg, t.speed_mps * dt_s / 1000.0);
}

double slantKm(const Station &s, const geo::GeoPoint &p, double alt_m, double radius_km) noexcept
{
    // port of Propagation.SlantRangeFromHeights(h, mylat, mylon, lat, lon, H, radius)
    return propagation::slantRangeFromHeights(s.height_asl_m, geo::distanceKm(s.position, p), alt_m,
                                              radius_km);
}

} // namespace

Look look(const Station &station, const geo::GeoPoint &target, double alt_m, double radius_km) noexcept
{
    // port of MapDlg.cs:bw_Track_DoWork, TRACK branch
    Look l;
    l.azimuth_deg = geo::bearingDeg(station.position, target);
    l.distance_km = geo::distanceKm(station.position, target);
    l.slant_range_km =
        propagation::slantRangeFromHeights(station.height_asl_m, l.distance_km, alt_m, radius_km);
    l.elevation_deg = propagation::epsilonFromHeights(station.height_asl_m, l.distance_km, alt_m, radius_km) /
                      std::numbers::pi * 180.0;
    return l;
}

double closingSpeedMps(const Station &station, const Target &target, double radius_km) noexcept
{
    constexpr double half_s = 0.5;
    double alt_before = 0.0;
    double alt_after = 0.0;
    const geo::GeoPoint before = moved(target, -half_s, alt_before);
    const geo::GeoPoint after = moved(target, half_s, alt_after);
    return closingSpeedFromSlantRanges(slantKm(station, before, alt_before, radius_km),
                                       slantKm(station, after, alt_after, radius_km), 2.0 * half_s);
}

double closingSpeedFromSlantRanges(double old_slant_km, double new_slant_km, double dt_s) noexcept
{
    // port of bw_Track_DoWork: myspeed = (old.MySlantRange - MySlantRange) * 1000.0 / timediff
    if (!(dt_s > 0.0))
        return 0.0;
    return (old_slant_km - new_slant_km) * 1000.0 / dt_s;
}

double dopplerShiftHz(double qrg_hz, double closing_speed_mps) noexcept
{
    return propagation::dopplerShiftHz(qrg_hz, closing_speed_mps);
}

TrackValues compute(const Station &my, const Station &dx, const Target &target, double qrg_hz,
                    double radius_km) noexcept
{
    TrackValues v;
    v.my = look(my, target.position, target.alt_m, radius_km);
    v.dx = look(dx, target.position, target.alt_m, radius_km);
    v.my_closing_mps = closingSpeedMps(my, target, radius_km);
    v.dx_closing_mps = closingSpeedMps(dx, target, radius_km);
    v.my_doppler_hz = dopplerShiftHz(qrg_hz, v.my_closing_mps);
    v.dx_doppler_hz = dopplerShiftHz(qrg_hz, v.dx_closing_mps);
    return v;
}

Look pointAtStation(const geo::GeoPoint &my, const geo::GeoPoint &dx) noexcept
{
    // port of MapDlg.cs ~5536 and ASShowPath: Track_SetAz = bearing, Track_SetEl = 0
    Look l;
    l.azimuth_deg = geo::bearingDeg(my, dx);
    l.distance_km = geo::distanceKm(my, dx);
    l.elevation_deg = 0.0;
    l.slant_range_km = 0.0;
    return l;
}

bool isRotatorReady(const Look &look) noexcept
{
    return !std::isnan(look.azimuth_deg) && !std::isnan(look.elevation_deg) && look.azimuth_deg >= 0.0 &&
           look.azimuth_deg < 360.0;
}

} // namespace jetsked::track
