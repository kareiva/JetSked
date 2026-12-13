// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Which propagation paths are shown, and what a map or chart draws for them.
// Port of AirScout/MapDlg.cs: UpdatePaths, DrawPath, GetMinH and the path
// part of UpdateCharts (~4109–4640), without any drawing.
//
// Two layers:
// - PathCalculator: synchronous. compute() resolves the stations, builds or
//   loads each path through net::NearestService and returns plain data. It
//   uses the station and propagation databases, so it must stay on one
//   worker thread (never the GUI thread).
// - PathController: a Worker that owns a PathCalculator on its own thread.
//   request() (called from one thread, e.g. the GUI's) cancels the calculation in
//   progress and queues the new one. Results arrive through pathsReady(),
//   which is emitted on the worker thread, so connect it with the default
//   (queued) connection from GUI objects.
//
// Stations are given as call + locator. A station with an exact position
// (upstream MyLat/MyLon) is given a 10-character locator, which places it
// to within a few metres (maidenhead::fromLatLon(p, false, 5)).
//
// Deviation D51: upstream drew the mutually visible part of a path as one
// polyline through every visible point, bridging the gaps where the path is
// not visible; JetSked returns each visible stretch separately.

#include "jetsked/core/band.h"
#include "jetsked/core/geo.h"
#include "jetsked/core/worker.h"
#include "jetsked/net/nearest_service.h"
#include "jetsked/propagation/propagation_path.h"

#include <QObject>

#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

namespace jetsked::appcore {

/// Upstream AIRSCOUTPATHMODE.
enum class PathMode : std::uint8_t { Single, Multi };

struct StationInput {
    std::string call;
    std::string loc; ///< 4–10 characters
    bool operator==(const StationInput &) const = default;
};

struct PathRequest {
    Band band = Band::B144M;
    PathMode mode = PathMode::Single;
    StationInput my;
    StationInput dx;                 ///< Single mode
    std::vector<StationInput> watch; ///< Multi mode: the checked watch-list entries
    /// Highest useful plane altitude [m] (upstream Planes_MaxAlt).
    double planes_max_alt_m = 12'200.0;
    /// Sample the terrain for the elevation chart (Single mode only, as upstream).
    bool terrain_profile = true;
};

/// Markers along the part of the path that planes below planes_max_alt_m
/// can use: its first point, its middle and its last point (DrawPath's
/// red/blue/yellow small markers).
struct HotSpots {
    geo::GeoPoint first;
    geo::GeoPoint middle;
    geo::GeoPoint last;
};

/// One shown path, ready to draw.
struct PathView {
    explicit PathView(net::PathResult r) : result(std::move(r)) {}

    net::PathResult result; ///< stations, QRV, band setting, PropagationPath
    /// One point per km from station 1; the last one is station 2 (D22).
    std::vector<propagation::InfoPoint> info_points;
    /// Per info point: min(max(H1, H2), planes_max_alt_m) [m]. Port of GetMinH.
    std::vector<double> min_h_m;
    /// The whole path as a polyline (the info points' positions).
    std::vector<geo::GeoPoint> route;
    /// Stretches where 0 < max(H1, H2) < planes_max_alt_m (D51).
    std::vector<std::vector<geo::GeoPoint>> visible;
    std::optional<HotSpots> hot;
    geo::GeoPoint midpoint;
    double bearing12_deg = 0.0;
    double distance_km = 0.0;
    /// Chart only (Single mode): terrain per km (ElevationPath::infoPoints)
    /// and the straight line of sight between the antennas per km. Upstream
    /// computed the line with the plain earth radius, not the effective one.
    std::vector<double> terrain_m;
    std::vector<double> los_m;
};

struct PathSet {
    std::uint64_t generation = 0; ///< the request this answers
    PathMode mode = PathMode::Single;
    Band band = Band::None;
    std::vector<PathView> paths;
    /// One message per station that was skipped (invalid, or the calculation failed).
    std::vector<QString> errors;
    /// Area to show: my station and every DX station (UpdatePaths' min/max).
    geo::GeoRect bounds;
    geo::GeoPoint center; ///< LatLon.MidPoint of the bounds' corners
};

/// Port of DrawPath's "mutual visible path": the stretches of \p points where
/// 0 < max(H1, H2) < \p max_alt_m, each as its own polyline (D51).
[[nodiscard]] std::vector<std::vector<geo::GeoPoint>>
visibleStretches(std::span<const propagation::InfoPoint> points, double max_alt_m);

/// Port of DrawPath's hot-path markers: the first and the last point with
/// max(H1, H2) < \p max_alt_m and their midpoint; nullopt unless there are two.
[[nodiscard]] std::optional<HotSpots> hotSpots(std::span<const propagation::InfoPoint> points,
                                               double max_alt_m);

class PathCalculator {
public:
    explicit PathCalculator(net::NearestService::Config config);

    /// Build every path of \p request. Returns an empty set with an error when
    /// cancelled; partial results are never returned.
    [[nodiscard]] PathSet compute(const PathRequest &request, const std::stop_token &stop = {});

    /// The drawing data of one already built path (no database access).
    [[nodiscard]] static PathView view(net::PathResult result, double planes_max_alt_m);

private:
    net::NearestService m_service;
};

class PathController : public Worker {
    Q_OBJECT

public:
    explicit PathController(net::NearestService::Config config, QObject *parent = nullptr);
    ~PathController() override;
    PathController(const PathController &) = delete;
    PathController &operator=(const PathController &) = delete;

    /// Queue \p request (starting the worker if needed) and cancel the one in
    /// progress. Call it from one thread (the GUI's); the worker side is
    /// synchronised. Returns the generation the result will carry.
    std::uint64_t request(PathRequest request);

Q_SIGNALS:
    /// Emitted on the worker thread for the newest request only.
    void pathsReady(const jetsked::appcore::PathSet &paths);

protected:
    void run(std::stop_token stop) override;

private:
    net::NearestService::Config m_config;
    std::mutex m_mutex;
    std::condition_variable_any m_wake;
    std::optional<PathRequest> m_pending;
    std::uint64_t m_generation = 0;
    std::stop_source m_current; ///< cancels the calculation in progress
};

} // namespace jetsked::appcore
