// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// The calculation behind Win-Test ASSETPATH and the web server's
// /propagationpath.json and /nearestplanes.json: resolve two stations from
// call and locator, build (or fetch) their propagation path, and score the
// planes in the cache against it.
//
// Port of the station/path part of MapDlg.cs:ASSetPath (~7178–7258) and
// Webserver.cs's path and nearest handlers. Upstream took the K-factor,
// clearance and QRV defaults from the band selected in the GUI, not the band
// of the request (deviation D33); JetSked uses the requested band throughout.
//
// Not thread-safe: the databases are opened in, and must be used from, the
// thread that first calls path() or nearest(). Give each server thread its
// own instance; the PlaneCache and ElevationSource may be shared.

#include "jetsked/aircraft/nearest_planes.h"
#include "jetsked/aircraft/plane_cache.h"
#include "jetsked/core/band.h"
#include "jetsked/core/band_settings.h"
#include "jetsked/core/result.h"
#include "jetsked/core/settings.h"
#include "jetsked/elevation/model.h"
#include "jetsked/elevation/tile_store.h"
#include "jetsked/propagation/propagation_cache.h"
#include "jetsked/propagation/propagation_path.h"
#include "jetsked/stations/station_db.h"
#include "jetsked/stations/station_site.h"

#include <QString>

#include <chrono>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace jetsked::net {

struct StationQuery {
    std::string call; ///< checked with callsign::check
    std::string loc;  ///< 4–10 character Maidenhead locator
};

struct PathQuery {
    Band band = Band::None;
    StationQuery my;
    StationQuery dx;
};

struct ResolvedStation {
    stations::StationSite site; ///< position (best case applied) and ground elevation
    stations::Qrv qrv;          ///< stored, or upstream's defaults for the band
    [[nodiscard]] double antennaAslM() const noexcept { return site.elevation_m + qrv.antenna_height_m; }
};

struct PathResult {
    ResolvedStation my;
    ResolvedStation dx;
    BandSetting band_setting;
    propagation::PropagationPath path;
    bool complete = true; ///< false if elevation tiles were missing on the way
};

struct NearestResult {
    PathResult path;
    std::chrono::system_clock::time_point at;
    /// Every plane in range, sorted by potential (high first), then minutes.
    std::vector<aircraft::NearestPlane> planes;
};

class NearestService {
public:
    struct Config {
        Settings settings;
        elevation::Model model = elevation::Model::Glo90;
        /// Not owned; must outlive the service. nullptr: flat terrain at 0 m.
        const elevation::ElevationSource *source = nullptr;
        /// stations.db3 and propagation/<model>.db3 live here. Empty: no
        /// station or path database (everything from the locators, nothing cached).
        QString data_dir;
        /// Shared, thread-safe. nullptr: nearest() returns no planes.
        std::shared_ptr<const aircraft::PlaneCache> planes;
        aircraft::NearestParams params; ///< max_dist_km is replaced by the band's
    };

    explicit NearestService(Config config);
    ~NearestService();
    NearestService(NearestService &&) noexcept;
    NearestService &operator=(NearestService &&) noexcept;
    NearestService(const NearestService &) = delete;
    NearestService &operator=(const NearestService &) = delete;

    /// Checks the query (band, calls, locators) and builds or loads the path.
    [[nodiscard]] Result<PathResult> path(const PathQuery &q, const std::stop_token &stop = {});
    /// path() plus the planes, extrapolated to \p at and scored.
    [[nodiscard]] Result<NearestResult> nearest(const PathQuery &q, std::chrono::system_clock::time_point at,
                                                const std::stop_token &stop = {});

    [[nodiscard]] const Config &config() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace jetsked::net
