// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/appcore/plane_controller.h"

#include "jetsked/appcore/logging.h"
#include "jetsked/appcore/path_controller.h"

#include <algorithm>
#include <limits>
#include <map>
#include <utility>

namespace jetsked::appcore {

namespace {

/// Upstream's IntQRB: double.MaxValue without a crossing.
double qrbOf(const aircraft::NearestPlane &p) noexcept
{
    return p.crossing ? p.qrb_km : std::numeric_limits<double>::max();
}

} // namespace

bool PlaneFilter::passes(const PlaneInfo &p) const noexcept
{
    return p.alt_m >= std::max(min_alt_m, 0.0) && p.category >= min_category;
}

bool PlaneFilter::isActive() const noexcept
{
    // port of UpdatePlanes' filter box colour
    return std::max(min_alt_m, 0.0) != 0.0 || min_category > PlaneCategory::Light;
}

std::vector<ShownPath> shownPaths(const PathSet &set)
{
    std::vector<ShownPath> out;
    out.reserve(set.paths.size());
    for (const auto &v : set.paths)
        out.push_back({.dx_call = v.result.dx.site.location.call,
                       .path = v.result.path,
                       .max_dist_km = v.result.band_setting.max_distance_km});
    return out;
}

PlaneSnapshot evaluatePlanes(std::chrono::system_clock::time_point at, std::span<const ShownPath> paths,
                             std::span<const PlaneInfo> planes, const PlaneOptions &options,
                             const std::set<std::string> &selected)
{
    // port of MapDlg.cs:UpdatePlanes
    PlaneSnapshot s;
    s.at = at;
    s.filter_active = options.filter.isActive();
    std::map<std::string, ActivePlane, std::less<>> active;
    for (std::size_t pi = 0; pi < paths.size(); ++pi) {
        const ShownPath &path = paths[pi];
        aircraft::NearestParams params = options.nearest;
        params.max_dist_km = path.max_dist_km;
        PathPlanes pp{.dx_call = path.dx_call, .highest_potential = 0, .nearest = std::nullopt};
        for (auto &plane : aircraft::nearestPlanes(at, path.path, planes, params)) {
            if (options.filter.passes(plane.plane) && plane.potential > pp.highest_potential)
                pp.highest_potential = plane.potential;
            // the nearest plane of this path
            if (qrbOf(plane) < path.max_dist_km) {
                if (!pp.nearest || plane.potential > pp.nearest->potential ||
                    (plane.potential == pp.nearest->potential && qrbOf(plane) < qrbOf(*pp.nearest)))
                    pp.nearest = plane;
            }
            // keep each plane with the path it does best on
            const auto it = active.find(plane.plane.hex);
            if (it == active.end()) {
                std::string hex = plane.plane.hex;
                active.emplace(std::move(hex), ActivePlane{.info = std::move(plane),
                                                           .path_index = pi,
                                                           .look = PlaneLook::Simple,
                                                           .selected = false,
                                                           .alarm = false});
                continue;
            }
            const auto &old = it->second.info;
            const bool better = (plane.crossing && plane.potential > old.potential) ||
                                (plane.potential == old.potential && qrbOf(plane) < qrbOf(old));
            if (better)
                it->second = ActivePlane{.info = std::move(plane),
                                         .path_index = pi,
                                         .look = PlaneLook::Simple,
                                         .selected = false,
                                         .alarm = false};
        }
        s.paths.push_back(std::move(pp));
    }

    // port of MapDlg.cs:DrawPlanes
    const bool single = paths.size() == 1;
    for (auto &[hex, a] : active) {
        const auto &p = a.info;
        if (!options.filter.passes(p.plane))
            continue;
        a.selected = selected.contains(hex);
        a.look = (p.potential == 100 || p.potential == 75 || p.potential == 50) ? PlaneLook::Detailed
                                                                                : PlaneLook::Simple;
        a.alarm = (p.potential == 100 || p.potential == 75) && qrbOf(p) < options.alarm.distance_km;
        if (a.selected)
            s.tracked = hex;
        if (single && p.crossing && qrbOf(p) <= paths.front().max_dist_km) {
            s.chart.push_back({.dist_km = geo::distanceKm(paths.front().path.endpoints().p1, *p.crossing),
                               .alt_m = p.plane.alt_m,
                               .call = p.plane.call,
                               .above_min_h = p.alt_diff_m > 0.0});
        }
        s.planes.push_back(std::move(a));
    }
    return s;
}

std::vector<AlarmEvent> AlarmMonitor::update(const PlaneSnapshot &s, const AlarmSettings &settings)
{
    std::vector<AlarmEvent> events;
    if (!settings.enabled) {
        m_active.clear();
        return events;
    }
    std::set<std::string> now;
    for (const auto &a : s.planes) {
        if (!a.alarm)
            continue;
        now.insert(a.info.plane.hex);
        if (!m_active.contains(a.info.plane.hex))
            events.push_back({.hex = a.info.plane.hex,
                              .call = a.info.plane.call,
                              .potential = a.info.potential,
                              .qrb_km = a.info.qrb_km,
                              .minutes = a.info.minutes});
    }
    m_active = std::move(now);
    return events;
}

PlaneController::PlaneController(std::shared_ptr<const aircraft::PlaneCache> cache,
                                 const PlaneOptions &options, QObject *parent)
    : Worker(parent), m_cache(std::move(cache)), m_options(options), m_clock([] { return Clock::now(); })
{}

PlaneController::~PlaneController()
{
    stop();
}

void PlaneController::setPaths(std::vector<ShownPath> paths)
{
    {
        const std::scoped_lock lock(m_mutex);
        m_paths = std::move(paths);
        m_selected.clear();
        m_dirty = true;
    }
    m_wake.notify_all();
}

void PlaneController::setOptions(const PlaneOptions &options)
{
    {
        const std::scoped_lock lock(m_mutex);
        m_options = options;
        m_dirty = true;
    }
    m_wake.notify_all();
}

void PlaneController::setClock(std::function<Clock::time_point()> clock)
{
    const std::scoped_lock lock(m_mutex);
    m_clock = clock ? std::move(clock) : std::function<Clock::time_point()>([] { return Clock::now(); });
}

void PlaneController::setSelected(const std::string &hex, bool selected)
{
    {
        const std::scoped_lock lock(m_mutex);
        if (selected)
            m_selected.insert(hex);
        else
            m_selected.erase(hex);
        m_dirty = true;
    }
    m_wake.notify_all();
}

void PlaneController::toggleSelected(const std::string &hex)
{
    {
        const std::scoped_lock lock(m_mutex);
        if (!m_selected.erase(hex))
            m_selected.insert(hex);
        m_dirty = true;
    }
    m_wake.notify_all();
}

void PlaneController::clearSelection()
{
    {
        const std::scoped_lock lock(m_mutex);
        m_selected.clear();
        m_dirty = true;
    }
    m_wake.notify_all();
}

void PlaneController::refresh()
{
    {
        const std::scoped_lock lock(m_mutex);
        m_dirty = true;
    }
    m_wake.notify_all();
}

PlaneSnapshot PlaneController::updateOnce()
{
    const std::scoped_lock serial(m_update);
    PlaneOptions options;
    std::vector<ShownPath> paths;
    std::set<std::string> selected;
    Clock::time_point at;
    {
        const std::scoped_lock lock(m_mutex);
        options = m_options;
        paths = m_paths;
        selected = m_selected;
        at = m_clock();
        m_dirty = false;
    }
    // D53: positions and scoring at the same time
    const std::vector<PlaneInfo> planes =
        m_cache ? m_cache->getAll(at, options.position_ttl) : std::vector<PlaneInfo>{};
    PlaneSnapshot s = evaluatePlanes(at, paths, planes, options, selected);
    const auto events = m_alarms.update(s, options.alarm);
    Q_EMIT planesUpdated(s);
    for (const auto &e : events)
        Q_EMIT alarmRaised(e);
    return s;
}

void PlaneController::run(std::stop_token stop)
{
    while (!stop.stop_requested()) {
        (void)updateOnce();
        std::chrono::milliseconds interval{};
        {
            const std::scoped_lock lock(m_mutex);
            interval = m_options.interval;
        }
        std::unique_lock lock(m_mutex);
        (void)m_wake.wait_for(lock, stop, interval, [this] { return m_dirty; });
    }
    qCDebug(jetsked_appcore) << "plane controller stopped";
}

} // namespace jetsked::appcore
