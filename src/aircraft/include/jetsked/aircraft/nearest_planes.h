// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Which planes can reflect signals between two stations, and how soon.
// Port of AirScout.Aircrafts/AircraftDatabase.cs:GetNearestPlanes and the
// minutes-to-crossing formula of AirScout/MapDlg.cs (ASNEAREST reply).

#include "jetsked/core/plane.h"
#include "jetsked/propagation/propagation_path.h"

#include <chrono>
#include <optional>
#include <span>
#include <vector>

namespace jetsked::aircraft {

struct NearestParams {
    /// Search radius around the path's mid point [km]: 0 = half the path
    /// length (upstream Planes_Filter_Max_Circumcircle default), < 0 = no limit.
    double max_radius_km = 0.0;
    /// "Near the path" distance [km]: the band's MaxDistance (default 10).
    double max_dist_km = 10.0;
    /// Highest useful crossing altitude [m] (Planes_MaxAlt, 12200).
    double max_alt_m = 12'200.0;
    /// How far below min_H a plane may be and still count [m] (Planes_MaxDelta, 1000).
    double max_delta_m = 1'000.0;
};

/// A plane and how it relates to the path. Port of the calculated
/// PlaneInfo fields (IntPoint, IntQRB, AltDiff, Angle, Eps, Theta, Squint,
/// Potential). Angles are in radians.
struct NearestPlane {
    PlaneInfo plane; ///< extrapolated to the calculation time
    /// Where the plane meets the path, if it does; IntPoint.
    std::optional<geo::GeoPoint> crossing;
    double qrb_km = 0.0;     ///< IntQRB: plane to crossing
    double min_h_m = 0.0;    ///< lowest altitude both stations see at the crossing
    double alt_diff_m = 0.0; ///< plane altitude − min_h
    double angle_rad = 0.0;  ///< between the track and the path towards station 2 (near planes)
    double eps1_rad = 0.0;
    double eps2_rad = 0.0;
    double theta1_rad = 0.0; ///< near planes only, as upstream
    double theta2_rad = 0.0;
    double squint_rad = 0.0;
    /// 100: near the path and high enough; 75: heading for the path and
    /// will be high enough; 50: close in altitude; 0: not useful.
    int potential = 0;
    /// Whole minutes until the crossing at the current ground speed;
    /// nullopt without a crossing or speed. Port of MapDlg's
    /// (int)(IntQRB / Speed / 1.852 * 60).
    std::optional<int> minutes;
};

/// Score every plane against \p path at time \p at. Upstream bugs fixed here
/// (each reproduced by Quirks::Upstream for golden tests):
/// - D5: in the "far" branch, Squint used the nearest intersection instead of
///   the one along the track;
/// - D28: the position was extrapolated on the caller's copy, and the
///   intersections were computed from the stale position;
/// - D29: a near plane below min_H scored 50 only if AltDiff > maxdelta,
///   which can never hold for a positive maxdelta (the far branch uses
///   −maxdelta).
[[nodiscard]] std::vector<NearestPlane>
nearestPlanes(std::chrono::system_clock::time_point at, const propagation::PropagationPath &path,
              std::span<const PlaneInfo> planes, const NearestParams &params = {},
              propagation::Quirks quirks = propagation::Quirks::Fixed);

} // namespace jetsked::aircraft
