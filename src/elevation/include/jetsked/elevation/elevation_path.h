// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Terrain profile along the great circle between two stations.
// Port of ScoutBase.Elevation/ElevationPath.cs (ElevationPathDesignator) and
// ScoutBase.Elevation/ElevationDatabase.cs:ElevationPathCreateFromLatLon /
// ElevationPathCreateFromBearing.
//
// Upstream samples Count = (int)(Distance · 1000 / StepWidth) + 1 points at
// d = 0, s, 2s, … (accumulated, s = StepWidth / 1000 km) along Bearing12 from
// station 1. The last sample lies at or before station 2; station 2 itself is
// only sampled when the distance is an exact multiple of the step width. The
// propagation code relies on sample i being i · StepWidth / 1000 km from
// station 1, so these positions are kept exactly.

#include "jetsked/core/geo.h"
#include "jetsked/core/result.h"
#include "jetsked/elevation/tile_store.h"

#include <cstddef>
#include <functional>
#include <stop_token>
#include <vector>

namespace jetsked::elevation {

/// Elevation at a point: the value plus whether the data there was complete.
using ElevationFn = std::function<ElevationSource::Sample(const geo::GeoPoint &)>;

/// Port of ElevationPathDesignator, without the database bookkeeping.
struct ElevationPath {
    geo::GeoPoint p1;          ///< station 1 (Lat1, Lon1)
    geo::GeoPoint p2;          ///< station 2 (Lat2, Lon2)
    double step_width_m = 0.0; ///< StepWidth
    /// Terrain elevation at each sample [m]; Path. Open water is 0.
    std::vector<double> elevation_m;
    /// False if any sample came from a tile that is published but not
    /// downloaded or damaged (deviation D16).
    bool valid = true;

    /// Count: number of samples.
    [[nodiscard]] std::size_t count() const noexcept { return elevation_m.size(); }
    /// Distance: great-circle distance p1 → p2 [km], recomputed like upstream.
    [[nodiscard]] double distanceKm() const noexcept { return geo::distanceKm(p1, p2); }
    /// Bearing12 [deg].
    [[nodiscard]] double bearing12Deg() const noexcept { return geo::bearingDeg(p1, p2); }
    /// Bearing21 [deg].
    [[nodiscard]] double bearing21Deg() const noexcept { return geo::bearingDeg(p2, p1); }
    /// Distance of sample \p i from station 1 [km]: i · StepWidth / 1000, the
    /// formula of ElevationPath.ToCSV and PropagationPathCreateFromLatLon.
    [[nodiscard]] double sampleDistanceKm(std::size_t i) const noexcept
    {
        return static_cast<double>(i) * step_width_m / 1000.0;
    }
    /// Position of sample \p i, as sampled (longitude normalised to [-180, 180)).
    [[nodiscard]] geo::GeoPoint samplePoint(std::size_t i) const noexcept;

    /// One elevation per whole km (Distance + 1 values) for the diagram.
    /// Port of ElevationPathDesignator.GetInfoPoints, with the sample index
    /// clamped to the path (deviation D18). Empty if the step width is not
    /// in (0, 1000] m.
    [[nodiscard]] std::vector<double> infoPoints() const;
};

/// Count = (int)(dist_km · 1000 / step_width_m) + 1, as the
/// ElevationPathDesignator constructor. 0 if the inputs are not finite or the
/// step width is not positive.
[[nodiscard]] std::size_t elevationPathSampleCount(double dist_km, double step_width_m) noexcept;

/// Build the profile from \p p1 to \p p2 with samples every \p step_width_m.
/// Port of ElevationDatabase.ElevationPathCreateFromLatLon (no averaging: only
/// upstream's ASTER models averaged, and JetSked has none). Fails on invalid
/// points or step width, or when \p stop is requested.
[[nodiscard]] Result<ElevationPath> createElevationPath(const geo::GeoPoint &p1, const geo::GeoPoint &p2,
                                                        double step_width_m, const ElevationFn &elevation,
                                                        const std::stop_token &stop = {});

/// Port of ElevationDatabase.ElevationPathCreateFromBearing: the end point is
/// destinationPoint(p1, bearing, dist), then the path is built between the
/// two points (so Bearing12 and Distance are recomputed from them).
[[nodiscard]] Result<ElevationPath> createElevationPathFromBearing(const geo::GeoPoint &p1,
                                                                   double bearing_deg, double dist_km,
                                                                   double step_width_m,
                                                                   const ElevationFn &elevation,
                                                                   const std::stop_token &stop = {});

/// Convenience: sample \p source.
[[nodiscard]] ElevationFn elevationFn(const ElevationSource &source);

} // namespace jetsked::elevation
