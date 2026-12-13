// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The radio horizon of a station: for every whole degree of azimuth, the
// lowest elevation angle that clears the terrain (plus Fresnel clearance)
// out to a given distance. Port of
// ScoutBase.Propagation/PropagationDatabase.cs:PropagationHorizonCreate and
// ScoutBase.Propagation/PropagationHorizon.cs.

#include "jetsked/core/geo.h"
#include "jetsked/core/result.h"
#include "jetsked/elevation/elevation_path.h"
#include "jetsked/elevation/local_obstruction.h"
#include "jetsked/propagation/propagation_cache.h"
#include "jetsked/propagation/propagation_path.h"

#include <QByteArray>

#include <array>
#include <functional>
#include <limits>
#include <optional>
#include <stop_token>

namespace jetsked::propagation {

/// Port of HorizonPoint.
struct HorizonPoint {
    double dist_km = 0.0;                                       ///< where the limiting obstacle is
    double eps_min_rad = std::numeric_limits<double>::lowest(); ///< Epsmin
    double elv_m = 0.0;                                         ///< terrain height there

    bool operator==(const HorizonPoint &) const = default;
};

struct HorizonRequest {
    HorizonKey key; ///< position, h_m (ground + antenna), dist_km, qrg, radius, F1 clearance, step
    double near_field_m = 100.0;
};

class PropagationHorizon {
public:
    static constexpr int kBearings = 360;

    PropagationHorizon() = default;
    PropagationHorizon(const HorizonKey &key, const std::array<HorizonPoint, kBearings> &points, bool valid);

    [[nodiscard]] const HorizonKey &key() const noexcept { return m_key; }
    [[nodiscard]] const std::array<HorizonPoint, kBearings> &points() const noexcept { return m_points; }
    [[nodiscard]] bool isValid() const noexcept { return m_valid; }

    /// The horizon at \p bearing_deg, rounded down to a whole degree and wrapped.
    [[nodiscard]] const HorizonPoint &at(double bearing_deg) const noexcept;

    /// Whether \p obstruction (seen from \p antenna_height_m above ground) is
    /// higher than the terrain horizon at any bearing. Upstream's loop for
    /// this never runs (`for (i = 0; i > 360; ...)`), so its flag is always
    /// false (deviation D23).
    [[nodiscard]] bool isLocallyObstructed(const elevation::LocalObstruction &obstruction,
                                           double antenna_height_m) const noexcept;

    /// The angle that limits the station at \p bearing_deg: the terrain
    /// horizon or the local obstruction, whichever is higher.
    [[nodiscard]] double effectiveEpsRad(double bearing_deg, const elevation::LocalObstruction *obstruction,
                                         double antenna_height_m) const noexcept;

    /// JetSked's BLOB for the PropagationHorizon table (upstream caches are
    /// not imported, D7): "JSKH", version 1, then 360 × (dist_km, eps_min_rad,
    /// elv_m) as little-endian doubles.
    [[nodiscard]] QByteArray toBlob() const;
    [[nodiscard]] static Result<PropagationHorizon> fromBlob(const HorizonKey &key, const QByteArray &blob);

private:
    HorizonKey m_key;
    std::array<HorizonPoint, kBearings> m_points{};
    bool m_valid = false;
};

/// Called after each bearing with (bearing, its point).
using HorizonProgress = std::function<void(int bearing_deg, const HorizonPoint &point)>;

/// Compute the horizon. Upstream sizes the Fresnel zone as if the target were
/// \p dist_km *beyond* each sample (F1Radius(qrg, d, dist)); JetSked uses the
/// distance to the end of the bearing line, F1Radius(qrg, d, dist − d)
/// (deviation D24). \p quirks = Upstream reproduces upstream for goldens.
[[nodiscard]] Result<PropagationHorizon> createPropagationHorizon(const HorizonRequest &request,
                                                                  const elevation::ElevationFn &elevation,
                                                                  const std::stop_token &stop = {},
                                                                  const HorizonProgress &progress = {},
                                                                  Quirks quirks = Quirks::Fixed);

/// Look the horizon up in \p cache (if given), else compute and store it when valid.
[[nodiscard]] Result<PropagationHorizon>
findOrCreatePropagationHorizon(PropagationCache *cache, const HorizonRequest &request,
                               const elevation::ElevationFn &elevation, const std::stop_token &stop = {},
                               const HorizonProgress &progress = {});

} // namespace jetsked::propagation
