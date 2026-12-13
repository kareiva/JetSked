// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/propagation/path_builder.h"

#include <QCoreApplication>

#include <chrono>

namespace jetsked::propagation {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::propagation", text);
}

} // namespace

Result<PropagationPath> createPropagationPath(const PathRequest &request,
                                              const elevation::ElevationPath &terrain,
                                              const std::stop_token &stop)
{
    const ProfileParams params{.h1_m = request.ends.h1_m,
                               .h2_m = request.ends.h2_m,
                               .qrg_ghz = request.settings.qrg_ghz,
                               .radius_km = request.settings.radius_km,
                               .f1_clearance = request.settings.f1_clearance,
                               .step_m = request.settings.step_m,
                               .near_field_m = request.near_field_m};
    const auto eps = epsilonMinFromProfile(terrain.elevation_m, params, stop);
    if (!eps)
        return fail(stop.stop_requested() ? tr("cancelled") : tr("the path has no terrain samples"));
    return PropagationPath(request.ends, request.settings, *eps, request.local_obstruction_rad,
                           terrain.valid);
}

// port of PropagationDatabase.cs:PropagationPathCreateFromLatLon
Result<PropagationPath> createPropagationPath(const PathRequest &request,
                                              const elevation::ElevationFn &elevation,
                                              const std::stop_token &stop)
{
    auto terrain = elevation::createElevationPath(request.ends.p1, request.ends.p2, request.settings.step_m,
                                                  elevation, stop);
    if (!terrain)
        return std::unexpected(terrain.error());
    return createPropagationPath(request, *terrain, stop);
}

// port of PropagationDatabase.cs:PropagationPathFindOrCreateFromLatLon
Result<PropagationPath> findOrCreatePropagationPath(PropagationCache *cache, const PathRequest &request,
                                                    const elevation::ElevationFn &elevation,
                                                    const std::stop_token &stop)
{
    if (cache) {
        auto hit = cache->findPath(request.ends, request.settings);
        if (!hit)
            return std::unexpected(hit.error());
        if (*hit)
            return PropagationPath(request.ends, request.settings, (*hit)->eps, request.local_obstruction_rad,
                                   true);
    }
    auto path = createPropagationPath(request, elevation, stop);
    if (path && cache && path->isValid()) {
        const auto now = std::chrono::time_point_cast<std::chrono::seconds>(std::chrono::system_clock::now());
        if (auto stored = cache->storePath(*path, now); !stored)
            return std::unexpected(stored.error());
    }
    return path;
}

} // namespace jetsked::propagation
