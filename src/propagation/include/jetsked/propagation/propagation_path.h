// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Propagation path between two stations: the minimum elevation angles each
// station needs to clear the terrain (plus Fresnel clearance), and from them
// the lowest aircraft altitude both can see at any point of the path.
// Port of ScoutBase.Propagation/PropagationPath.cs and the path loop of
// ScoutBase.Propagation/PropagationDatabase.cs:PropagationPathCreateFromLatLon.

#include "jetsked/core/geo.h"

#include <optional>
#include <span>
#include <stop_token>
#include <vector>

namespace jetsked::propagation {

/// Reproduce an upstream bug instead of JetSked's fix. Only golden tests use
/// Upstream (AGENTS.md §6; see docs/upstream-deviations.md).
enum class Quirks : bool { Fixed, Upstream };

struct EpsilonMin {
    double eps1_min_rad = 0.0; ///< station 1: lowest elevation angle clearing the path
    double eps2_min_rad = 0.0; ///< station 2
};

struct ProfileParams {
    double h1_m = 0.0;         ///< station 1 antenna height above sea level
    double h2_m = 0.0;         ///< station 2 antenna height above sea level
    double qrg_ghz = 0.0;      ///< frequency, for the Fresnel zone
    double radius_km = 0.0;    ///< effective earth radius (6371 × k)
    double f1_clearance = 0.0; ///< required fraction of the first Fresnel zone
    double step_m = 0.0;       ///< spacing of the profile samples
    /// Samples closer than this to a station are evaluated at this distance
    /// (upstream NearFieldSuppression, default 0).
    double near_field_m = 0.0;
};

/// The eps-min loop of PropagationPathCreateFromLatLon over a terrain profile:
/// \p elevation_m[i] lies i × step from station 1, and the profile ends at
/// station 2, so the path length is (n − 1) × step. Returns nullopt for an
/// empty profile, a non-positive step or a stop request.
[[nodiscard]] std::optional<EpsilonMin> epsilonMinFromProfile(std::span<const double> elevation_m,
                                                              const ProfileParams &params,
                                                              const std::stop_token &stop = {});

/// A point of the path with the lowest altitudes visible to each station.
struct InfoPoint {
    geo::GeoPoint position;
    double dist_km = 0.0; ///< from station 1
    double h1_m = 0.0;    ///< lowest altitude station 1 sees here
    double h2_m = 0.0;    ///< lowest altitude station 2 sees here
    double f1_m = 0.0;    ///< first Fresnel zone radius here
};

/// Where a line from a plane crosses the path.
struct Intersection {
    geo::GeoPoint position;
    double qrb_km = 0.0;   ///< from the plane to the crossing
    double min_h_m = 0.0;  ///< lowest altitude both stations see at the crossing
    double dist1_km = 0.0; ///< from station 1
    double dist2_km = 0.0; ///< from station 2
};

class PropagationPath {
public:
    struct Endpoints {
        geo::GeoPoint p1;
        double h1_m = 0.0;
        geo::GeoPoint p2;
        double h2_m = 0.0;
    };
    struct Settings {
        double qrg_ghz = 0.0;
        double radius_km = 0.0;
        double f1_clearance = 0.0;
        double step_m = 0.0;
    };

    /// \p local_obstruction_rad: elevation angle station 1's surroundings block
    /// towards station 2 (LocalObstruction); nullopt if none is known.
    PropagationPath(const Endpoints &ends, const Settings &settings, EpsilonMin eps,
                    std::optional<double> local_obstruction_rad = std::nullopt, bool valid = true);

    [[nodiscard]] const Endpoints &endpoints() const noexcept { return m_ends; }
    [[nodiscard]] const Settings &settings() const noexcept { return m_settings; }
    [[nodiscard]] const EpsilonMin &epsilonMin() const noexcept { return m_eps; }
    [[nodiscard]] bool isValid() const noexcept { return m_valid; }
    [[nodiscard]] std::optional<double> localObstructionRad() const noexcept { return m_obstruction; }

    /// The terrain does not limit station 1 as much as its surroundings do.
    [[nodiscard]] bool isLocallyObstructed() const noexcept;

    [[nodiscard]] double bearing12Deg() const noexcept;
    [[nodiscard]] double bearing21Deg() const noexcept;
    [[nodiscard]] double distanceKm() const noexcept;
    [[nodiscard]] geo::GeoPoint midPoint() const noexcept;

    /// Lowest altitudes visible to each station at \p dist_km from station 1.
    /// Port of GetInfoPoint. Upstream passes the whole path length where the
    /// distance from station 1 belongs into F1Radius (deviation D20).
    [[nodiscard]] InfoPoint infoPoint(double dist_km, Quirks quirks = Quirks::Fixed) const;

    /// Info points every kilometre from station 1. Port of GetInfoPoints:
    /// upstream's last point lies up to 1 km beyond station 2; JetSked's last
    /// point is station 2 itself (deviation D22).
    [[nodiscard]] std::vector<InfoPoint> infoPoints(Quirks quirks = Quirks::Fixed) const;

    /// Crossing of the line from \p from along \p bearing_deg with the path's
    /// great circle. Port of GetIntersectionPoint:
    /// - \p max_distance_km < 0: always return the crossing;
    /// - == 0: only if it is at most half the path length away;
    /// - > 0: only if it is at most \p max_distance_km away. Upstream rejects
    ///   the near crossings instead (deviation D21); no upstream caller uses it.
    [[nodiscard]] std::optional<Intersection> intersection(const geo::GeoPoint &from, double bearing_deg,
                                                           double max_distance_km,
                                                           Quirks quirks = Quirks::Fixed) const;

private:
    [[nodiscard]] double eps1Effective() const noexcept;

    Endpoints m_ends;
    Settings m_settings;
    EpsilonMin m_eps;
    std::optional<double> m_obstruction;
    bool m_valid;
};

} // namespace jetsked::propagation
