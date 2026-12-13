// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The live planes around the shown paths: scoring, filtering, selection and
// alarms. Port of AirScout/MapDlg.cs: UpdatePlanes and DrawPlanes
// (~4956–5235) and Alarm (~3457), without any drawing.
//
// Two layers:
// - evaluatePlanes() and AlarmMonitor: synchronous and pure (no I/O), for
//   tests and for callers that run their own loop.
// - PlaneController: a Worker that takes a snapshot of the shared PlaneCache
//   every interval on its own thread and emits planesUpdated() and
//   alarmRaised() there. Its setters are thread-safe and may be called from
//   the GUI thread; connect the signals with the default (queued) connection.
//
// Deviations:
// - D52: upstream hid planes below Planes_MinAlt (the feeds' lower limit) in
//   the map but used the user's filter Planes_Filter_Min_Alt for the
//   watch-list potential, so the altitude filter never hid a plane. JetSked
//   applies the filter (PlaneFilter) to both.
// - D53: upstream took the plane positions at CurrentTime (the replay time in
//   history mode) but scored them at DateTime.UtcNow; JetSked uses one time.
// - D54: upstream raised the alarm on every update while a plane stayed in
//   range, and reported only the last plane's call; AlarmMonitor reports each
//   plane once when it enters the alarm range, and keeps a level for the
//   alarm box.

#include "jetsked/aircraft/nearest_planes.h"
#include "jetsked/aircraft/plane_cache.h"
#include "jetsked/core/plane.h"
#include "jetsked/core/worker.h"
#include "jetsked/propagation/propagation_path.h"

#include <QObject>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

namespace jetsked::appcore {

struct PathSet;

/// The user's plane filter (upstream Planes_Filter_Min_Alt and
/// Planes_Filter_Min_Category).
struct PlaneFilter {
    double min_alt_m = 0.0; ///< negative counts as 0
    PlaneCategory min_category = PlaneCategory::None;
    [[nodiscard]] bool passes(const PlaneInfo &p) const noexcept;
    /// Upstream coloured the filter box when this holds.
    [[nodiscard]] bool isActive() const noexcept;
    bool operator==(const PlaneFilter &) const = default;
};

struct AlarmSettings {
    bool enabled = false;       ///< Alarm_Activate
    double distance_km = 100.0; ///< Alarm_Distance: crossing closer than this
    bool operator==(const AlarmSettings &) const = default;
};

struct PlaneOptions {
    PlaneFilter filter;
    /// max_radius_km (Planes_Filter_Max_Circumcircle), max_alt_m
    /// (Planes_MaxAlt), max_delta_m (Planes_MaxDelta). max_dist_km is
    /// replaced by each path's band setting.
    aircraft::NearestParams nearest;
    std::chrono::seconds position_ttl = aircraft::PlaneCache::kDefaultTtl; ///< Planes_Position_TTL
    AlarmSettings alarm;
    std::chrono::milliseconds interval{1000}; ///< PlaneController's update period
};

/// A path the planes are scored against.
struct ShownPath {
    std::string dx_call;
    propagation::PropagationPath path;
    double max_dist_km = 10.0; ///< the band's MaxDistance
};

/// The paths of a PathSet, in order.
[[nodiscard]] std::vector<ShownPath> shownPaths(const PathSet &set);

/// How the map shows a plane: potential 50, 75 or 100 detailed, else simple.
enum class PlaneLook : std::uint8_t { Simple, Detailed };

struct ActivePlane {
    aircraft::NearestPlane info;
    std::size_t path_index = 0; ///< the path it scores best against
    PlaneLook look = PlaneLook::Simple;
    bool selected = false;
    /// Potential 75 or 100 and the crossing closer than the alarm distance.
    bool alarm = false;
};

/// A plane in the single-path chart: crossing distance from my station and altitude.
struct ChartPlane {
    double dist_km = 0.0;
    double alt_m = 0.0;
    std::string call;
    bool above_min_h = false; ///< AltDiff > 0 (Planes_Hi; else Planes_Lo)
};

struct PathPlanes {
    std::string dx_call;
    /// Best potential of a plane passing the filter (watch-list colour).
    int highest_potential = 0;
    /// Best plane within the band's MaxDistance: highest potential, then nearest.
    std::optional<aircraft::NearestPlane> nearest;
};

struct PlaneSnapshot {
    std::chrono::system_clock::time_point at;
    /// The planes passing the filter, each with its best path, ordered by hex.
    std::vector<ActivePlane> planes;
    std::vector<PathPlanes> paths;      ///< one per shown path
    std::vector<ChartPlane> chart;      ///< only with exactly one shown path
    std::optional<std::string> tracked; ///< hex of the selected plane to track; nullopt: stop tracking
    bool filter_active = false;
};

/// Port of UpdatePlanes + DrawPlanes for one moment. \p planes are already
/// extrapolated to \p at (PlaneCache::getAll).
[[nodiscard]] PlaneSnapshot evaluatePlanes(std::chrono::system_clock::time_point at,
                                           std::span<const ShownPath> paths,
                                           std::span<const PlaneInfo> planes, const PlaneOptions &options,
                                           const std::set<std::string> &selected);

struct AlarmEvent {
    std::string hex;
    std::string call;
    int potential = 0;
    double qrb_km = 0.0;
    std::optional<int> minutes;
};

/// Edge-triggered alarms (D54).
class AlarmMonitor {
public:
    /// The planes of \p s that have just started to alarm. Nothing while
    /// \p settings.enabled is false.
    std::vector<AlarmEvent> update(const PlaneSnapshot &s, const AlarmSettings &settings);
    /// Some plane is in alarm range now.
    [[nodiscard]] bool active() const noexcept { return !m_active.empty(); }
    void reset() { m_active.clear(); }

private:
    std::set<std::string> m_active;
};

class PlaneController : public Worker {
    Q_OBJECT

public:
    using Clock = std::chrono::system_clock;

    PlaneController(std::shared_ptr<const aircraft::PlaneCache> cache, const PlaneOptions &options,
                    QObject *parent = nullptr);
    ~PlaneController() override;
    PlaneController(const PlaneController &) = delete;
    PlaneController &operator=(const PlaneController &) = delete;

    /// New paths; clears the selection, as UpdatePaths did.
    void setPaths(std::vector<ShownPath> paths);
    void setOptions(const PlaneOptions &options);
    /// The time source; default Clock::now. A replay passes its own.
    void setClock(std::function<Clock::time_point()> clock);
    void setSelected(const std::string &hex, bool selected);
    void toggleSelected(const std::string &hex);
    void clearSelection();
    /// Update now instead of at the next interval.
    void refresh();

    /// One update on the calling thread (what run() does every interval).
    PlaneSnapshot updateOnce();

Q_SIGNALS:
    void planesUpdated(const jetsked::appcore::PlaneSnapshot &snapshot);
    void alarmRaised(const jetsked::appcore::AlarmEvent &event);

protected:
    void run(std::stop_token stop) override;

private:
    std::shared_ptr<const aircraft::PlaneCache> m_cache;
    std::mutex m_mutex;
    std::condition_variable_any m_wake;
    bool m_dirty = false;
    PlaneOptions m_options;
    std::vector<ShownPath> m_paths;
    std::set<std::string> m_selected;
    std::function<Clock::time_point()> m_clock;
    AlarmMonitor m_alarms; ///< only touched by updateOnce()
    std::mutex m_update;   ///< serialises updateOnce()
};

} // namespace jetsked::appcore
