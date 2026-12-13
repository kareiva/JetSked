// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Earth-curvature geometry for aircraft scatter. Port of
// ScoutBase.Core/Propagation.cs.
//
// Units as upstream, carried in the names: heights in m, distances and the
// effective earth radius in km (radius = 6371 km × k-factor), angles in rad.

namespace jetsked::propagation {

/// Earth-centre angle between an observer and an object `dist_km` away [rad].
[[nodiscard]] double alphaFromDistance(double dist_km, double radius_km) noexcept;

/// Straight-line distance from an observer at `h_m` to an object at `H_m`,
/// `dist_km` away along the surface [km].
[[nodiscard]] double slantRangeFromHeights(double h_m, double dist_km, double H_m, double radius_km) noexcept;

/// Elevation angle at which an observer at `h_m` sees an object at `H_m`,
/// `dist_km` away [rad].
[[nodiscard]] double epsilonFromHeights(double h_m, double dist_km, double H_m, double radius_km) noexcept;

/// Angle at which the observer's wavefront meets the object's local
/// horizontal [rad].
[[nodiscard]] double thetaFromHeights(double h_m, double dist_km, double H_m, double radius_km) noexcept;

/// Height of a point `dist_km` away that an observer at `h_m` sees at
/// elevation `eps_rad` [m]. The lowest visible height above a horizon angle.
[[nodiscard]] double heightFromEpsilon(double h_m, double dist_km, double eps_rad, double radius_km) noexcept;

/// Largest distance at which an object at `H_m` is still seen at elevation
/// `eps_rad` by an observer at `h_m` [km].
[[nodiscard]] double distanceFromEpsilon(double h_m, double H_m, double eps_rad, double radius_km) noexcept;

/// Radius of the first Fresnel zone [m]: sqrt(300/f · d1·d2/(d1+d2)).
/// The frequency is in **GHz** (upstream's convention).
[[nodiscard]] double f1RadiusM(double qrg_ghz, double d1_km, double d2_km) noexcept;

/// Radio line-of-sight distance between heights `h1_m` and `h2_m` [km].
[[nodiscard]] double visibilityDistanceKm(double h1_m, double h2_m, double radius_km) noexcept;

/// Doppler shift [Hz] of `qrg_hz` for a radial (closing) speed in m/s:
/// positive while the source approaches, which raises the frequency
/// (qrg − qrg·c/(c+v) > 0 for v > 0). Uses c = 3e8 m/s, as upstream.
[[nodiscard]] double dopplerShiftHz(double qrg_hz, double speed_mps) noexcept;

} // namespace jetsked::propagation
