// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/appcore/path_controller.h"

#include "jetsked/appcore/logging.h"
#include "jetsked/core/propagation_math.h"
#include "jetsked/elevation/elevation_path.h"
#include "jetsked/elevation/model.h"

#include <algorithm>
#include <utility>

namespace jetsked::appcore {

namespace {

/// Port of MapDlg.cs:GetMinH.
double minH(double max_alt_m, double h1_m, double h2_m) noexcept
{
    return std::min(std::max(h1_m, h2_m), max_alt_m);
}

QString stationText(const StationInput &s)
{
    return QStringLiteral("%1 %2").arg(QString::fromStdString(s.call), QString::fromStdString(s.loc));
}

} // namespace

PathCalculator::PathCalculator(net::NearestService::Config config) : m_service(std::move(config)) {}

std::vector<std::vector<geo::GeoPoint>> visibleStretches(std::span<const propagation::InfoPoint> points,
                                                         double max_alt_m)
{
    std::vector<std::vector<geo::GeoPoint>> out;
    bool inside = false;
    for (const auto &p : points) {
        const double h = std::max(p.h1_m, p.h2_m);
        const bool visible = h > 0.0 && h < max_alt_m;
        if (visible) {
            if (!inside)
                out.emplace_back();
            out.back().push_back(p.position);
        }
        inside = visible;
    }
    return out;
}

std::optional<HotSpots> hotSpots(std::span<const propagation::InfoPoint> points, double max_alt_m)
{
    std::optional<std::size_t> first;
    std::optional<std::size_t> last;
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (std::max(points[i].h1_m, points[i].h2_m) >= max_alt_m)
            continue;
        if (!first)
            first = i;
        else
            last = i;
    }
    if (!first || !last)
        return std::nullopt;
    const auto &a = points[*first].position;
    const auto &b = points[*last].position;
    return HotSpots{.first = a, .middle = geo::midPoint(a, b), .last = b};
}

PathView PathCalculator::view(net::PathResult result, double planes_max_alt_m)
{
    // port of MapDlg.cs:DrawPath
    PathView v(std::move(result));
    const auto &path = v.result.path;
    v.info_points = path.infoPoints();
    v.midpoint = path.midPoint();
    v.bearing12_deg = path.bearing12Deg();
    v.distance_km = path.distanceKm();
    v.min_h_m.reserve(v.info_points.size());
    v.route.reserve(v.info_points.size());
    for (const auto &p : v.info_points) {
        v.min_h_m.push_back(minH(planes_max_alt_m, p.h1_m, p.h2_m));
        v.route.push_back(p.position);
    }
    v.visible = visibleStretches(v.info_points, planes_max_alt_m);
    v.hot = hotSpots(v.info_points, planes_max_alt_m);
    return v;
}

PathSet PathCalculator::compute(const PathRequest &request, const std::stop_token &stop)
{
    // port of MapDlg.cs:UpdatePaths
    PathSet set;
    set.mode = request.mode;
    set.band = request.band;

    std::vector<StationInput> dx;
    if (request.mode == PathMode::Single)
        dx.push_back(request.dx);
    else
        dx = request.watch;

    for (const auto &station : dx) {
        if (stop.stop_requested())
            break;
        const net::PathQuery q{.band = request.band,
                               .my = {.call = request.my.call, .loc = request.my.loc},
                               .dx = {.call = station.call, .loc = station.loc}};
        auto r = m_service.path(q, stop);
        if (!r) {
            set.errors.push_back(QStringLiteral("%1: %2").arg(stationText(station), r.error().message));
            continue;
        }
        set.paths.push_back(view(std::move(*r), request.planes_max_alt_m));
    }
    if (stop.stop_requested()) {
        PathSet cancelled;
        cancelled.mode = request.mode;
        cancelled.band = request.band;
        cancelled.errors.push_back(QStringLiteral("cancelled"));
        return cancelled;
    }

    // the chart, single mode only (port of UpdateCharts)
    if (request.mode == PathMode::Single && request.terrain_profile && !set.paths.empty()) {
        auto &v = set.paths.front();
        const auto &cfg = m_service.config();
        const elevation::ElevationFn fn = cfg.source ? elevation::elevationFn(*cfg.source)
                                                     : elevation::ElevationFn([](const geo::GeoPoint &) {
                                                           return elevation::ElevationSource::Sample{};
                                                       });
        const auto &ends = v.result.path.endpoints();
        if (auto e = elevation::createElevationPath(ends.p1, ends.p2,
                                                    elevation::model::defaultStepWidthM(cfg.model), fn, stop))
            v.terrain_m = e->infoPoints();
        else
            set.errors.push_back(QStringLiteral("terrain profile: %1").arg(e.error().message));
        const double eps_los =
            propagation::epsilonFromHeights(ends.h1_m, v.distance_km, ends.h2_m, geo::kEarthRadiusKm);
        const std::size_t n = v.terrain_m.empty() ? v.info_points.size() : v.terrain_m.size();
        v.los_m.reserve(n);
        for (std::size_t i = 0; i < n; ++i)
            v.los_m.push_back(propagation::heightFromEpsilon(ends.h1_m, static_cast<double>(i), eps_los,
                                                             geo::kEarthRadiusKm));
    }

    // the area to show: my station and every DX end
    if (!set.paths.empty()) {
        const auto &my = set.paths.front().result.path.endpoints().p1;
        geo::GeoRect b{.min_lat_deg = my.lat_deg,
                       .min_lon_deg = my.lon_deg,
                       .max_lat_deg = my.lat_deg,
                       .max_lon_deg = my.lon_deg};
        for (const auto &v : set.paths) {
            const auto &p2 = v.result.path.endpoints().p2;
            b.min_lat_deg = std::min(b.min_lat_deg, p2.lat_deg);
            b.min_lon_deg = std::min(b.min_lon_deg, p2.lon_deg);
            b.max_lat_deg = std::max(b.max_lat_deg, p2.lat_deg);
            b.max_lon_deg = std::max(b.max_lon_deg, p2.lon_deg);
        }
        set.bounds = b;
        set.center = geo::midPoint({.lat_deg = b.min_lat_deg, .lon_deg = b.min_lon_deg},
                                   {.lat_deg = b.max_lat_deg, .lon_deg = b.max_lon_deg});
    }
    return set;
}

PathController::PathController(net::NearestService::Config config, QObject *parent)
    : Worker(parent), m_config(std::move(config))
{}

PathController::~PathController()
{
    stop();
}

std::uint64_t PathController::request(PathRequest request)
{
    std::uint64_t generation = 0;
    {
        const std::scoped_lock lock(m_mutex);
        m_pending = std::move(request);
        generation = ++m_generation;
        m_current.request_stop();
    }
    m_wake.notify_all();
    if (!isRunning())
        start();
    return generation;
}

void PathController::run(std::stop_token stop)
{
    // the databases are opened here, on the worker thread, and used only here
    PathCalculator calculator(m_config);
    while (!stop.stop_requested()) {
        PathRequest request;
        std::uint64_t generation = 0;
        std::stop_token token;
        {
            std::unique_lock lock(m_mutex);
            if (!m_wake.wait(lock, stop, [this] { return m_pending.has_value(); }))
                break;
            if (!m_pending)
                continue;
            request = std::move(*m_pending);
            m_pending.reset();
            generation = m_generation;
            m_current = std::stop_source{};
            token = m_current.get_token();
        }
        // a stop of the worker cancels the calculation too
        std::stop_source link;
        const std::stop_callback on_stop(stop, [&link] { link.request_stop(); });
        const std::stop_callback on_new(token, [&link] { link.request_stop(); });
        PathSet set = calculator.compute(request, link.get_token());
        if (link.stop_requested())
            continue;
        set.generation = generation;
        qCDebug(jetsked_appcore) << "paths ready:" << set.paths.size() << "path(s)," << set.errors.size()
                                 << "error(s)";
        Q_EMIT pathsReady(set);
    }
}

} // namespace jetsked::appcore
