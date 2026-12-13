// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Antenna tracking of a plane: azimuth, elevation, slant range and Doppler
// shift as seen from a station. Port of the TRACK branch of
// AirScout/MapDlg.cs:bw_Track_DoWork (~8060–8135) and of the single-shot
// antenna direction (Track_SetAz/Track_SetEl, MapDlg.cs ~5530 and
// ASShowPath ~7170).
//
// Units are in the names. Distances along the surface use the plain earth
// radius (geo::distanceKm), elevation and slant range use the effective
// radius (6371 km × k-factor), exactly as upstream.
//
// Deviation D50: upstream derived the closing speed from two successive
// tracking cycles (the difference of the slant ranges), so the first cycle
// after selecting a plane had no Doppler at all and every later value lagged
// one cycle behind. JetSked differentiates the slant range along the plane's
// own velocity (track, ground speed, vertical rate) at the moment of the
// calculation. closingSpeedFromSlantRanges() keeps upstream's formula.

#include "jetsked/core/geo.h"

#include <optional>

namespace jetsked::track {

/// The antenna end of a station.
struct Station {
    geo::GeoPoint position;
    double height_asl_m = 0.0; ///< ground elevation + antenna height
};

/// A plane at the time of the calculation.
struct Target {
    geo::GeoPoint position;
    double alt_m = 0.0;
    double track_deg = 0.0;
    double speed_mps = 0.0;           ///< ground speed
    std::optional<double> vspeed_mps; ///< climb rate; nullopt counts as level flight
};

/// Where a station has to point.
struct Look {
    double azimuth_deg = 0.0;   ///< initial great-circle bearing, [0, 360)
    double elevation_deg = 0.0; ///< over the effective earth
    double distance_km = 0.0;   ///< along the surface
    double slant_range_km = 0.0;
};

/// The look from \p station to a point at \p alt_m above \p target.
[[nodiscard]] Look look(const Station &station, const geo::GeoPoint &target, double alt_m,
                        double radius_km) noexcept;

/// Rate at which the slant range from \p station to \p target shrinks [m/s]:
/// positive while the plane approaches. Central difference of the slant range
/// over ±0.5 s of dead reckoning along the track (D50).
[[nodiscard]] double closingSpeedMps(const Station &station, const Target &target, double radius_km) noexcept;

/// Upstream's closing speed from two tracking cycles:
/// (old − new) · 1000 / dt; 0 unless dt > 0.
[[nodiscard]] double closingSpeedFromSlantRanges(double old_slant_km, double new_slant_km,
                                                 double dt_s) noexcept;

/// Doppler shift of \p qrg_hz for a closing speed [Hz]: qrg − qrg·c/(c+v)
/// with c = 3e8 m/s (propagation::dopplerShiftHz). Positive (frequency
/// raised) while approaching, which is how upstream fed it.
[[nodiscard]] double dopplerShiftHz(double qrg_hz, double closing_speed_mps) noexcept;

/// Everything bw_Track_DoWork computed for a tracked plane (TrackValues).
struct TrackValues {
    Look my;
    Look dx;
    double my_closing_mps = 0.0;
    double dx_closing_mps = 0.0;
    double my_doppler_hz = 0.0;
    double dx_doppler_hz = 0.0;
};

[[nodiscard]] TrackValues compute(const Station &my, const Station &dx, const Target &target, double qrg_hz,
                                  double radius_km) noexcept;

/// The single-shot direction towards the DX station: upstream turned the
/// antenna to the bearing my → dx at elevation 0 (Track_SetAz/Track_SetEl).
[[nodiscard]] Look pointAtStation(const geo::GeoPoint &my, const geo::GeoPoint &dx) noexcept;

/// The rotator check before upstream sent anything: azimuth and elevation are
/// numbers and 0 ≤ azimuth < 360.
[[nodiscard]] bool isRotatorReady(const Look &look) noexcept;

} // namespace jetsked::track
