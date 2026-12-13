// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Builds propagation paths from terrain: elevation path → eps-min loop →
// PropagationPath, with the propagation cache in front.
// Port of ScoutBase.Propagation/PropagationDatabase.cs:
// PropagationPathCreateFromLatLon and PropagationPathFindOrCreateFromLatLon.

#include "jetsked/core/result.h"
#include "jetsked/elevation/elevation_path.h"
#include "jetsked/propagation/propagation_cache.h"
#include "jetsked/propagation/propagation_path.h"

#include <optional>
#include <stop_token>

namespace jetsked::propagation {

/// Upstream's Path_NearFieldSuppression default [m].
inline constexpr double kDefaultNearFieldM = 100.0;

struct PathRequest {
    PropagationPath::Endpoints ends; ///< heights: ground elevation + antenna height
    PropagationPath::Settings settings;
    double near_field_m = kDefaultNearFieldM;
    /// LocalObstruction::epsilonRad towards station 2; nullopt if none.
    std::optional<double> local_obstruction_rad;
};

/// Sample the terrain between the stations at settings.step_m and run the
/// eps-min loop. The path is invalid when its elevation path is (deviation D16).
[[nodiscard]] Result<PropagationPath> createPropagationPath(const PathRequest &request,
                                                            const elevation::ElevationFn &elevation,
                                                            const std::stop_token &stop = {});

/// The same from an existing elevation path (e.g. one already shown in the UI).
[[nodiscard]] Result<PropagationPath> createPropagationPath(const PathRequest &request,
                                                            const elevation::ElevationPath &terrain,
                                                            const std::stop_token &stop = {});

/// Look the path up in \p cache (if given); compute and store it when it is
/// missing. Only valid paths are stored, as upstream.
[[nodiscard]] Result<PropagationPath> findOrCreatePropagationPath(PropagationCache *cache,
                                                                  const PathRequest &request,
                                                                  const elevation::ElevationFn &elevation,
                                                                  const std::stop_token &stop = {});

} // namespace jetsked::propagation
