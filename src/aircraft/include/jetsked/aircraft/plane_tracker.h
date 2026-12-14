// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The plane the user tracks, and where it is seen from my station: azimuth,
// elevation angle (over the band's effective earth), distance and slant range.
// Port of the TRACK mode of AirScout/MapDlg.cs: a plane is picked in
// gm_Main_OnMarkerClick, bw_Track_DoWork reads it with
// Planes.Get(Track_CurrentPlane, time, Planes_Position_TTL) and computes the
// look (track::look), and DrawPlanes stops tracking once the plane is gone.
//
// Qt-free and single-threaded: the owner (the main window) calls track(),
// stop() and update() on one thread, and listeners run on that thread. The
// GUI read-out listens now; the rotator, the UDP tracking broadcasts and the
// Doppler correction can listen later (and hand the values to their workers).
//
// Deviation D62: upstream cleared the selected plane whenever the path was
// recalculated (UpdatePaths) and stopped tracking as soon as the plane was not
// drawn (outside the shown planes' filter or circumcircle). JetSked keeps the
// tracked plane across path and DX changes and drops it only when the plane
// cache has no position for it within the position TTL (no report for that
// long, or its feed was switched off).

#include "jetsked/aircraft/plane_cache.h"
#include "jetsked/core/plane.h"
#include "jetsked/core/track.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace jetsked::aircraft {

/// A tracked plane at one moment.
struct TrackedPlane {
    PlaneInfo plane;                 ///< extrapolated to `at`
    std::optional<track::Look> look; ///< nullopt while my station is unknown
    std::chrono::system_clock::time_point at;
};

class PlaneTracker {
public:
    using Clock = std::chrono::system_clock;

    enum class State : std::uint8_t {
        Idle,     ///< nothing tracked
        Tracking, ///< current() holds the newest values
        Lost,     ///< the plane disappeared; lost() holds its last values
    };
    enum class Event : std::uint8_t {
        Started, ///< track() picked a plane (current() is set)
        Updated, ///< new position or new station
        Lost,    ///< the plane left the cache; tracking stopped
        Stopped, ///< stop(), or track() of a plane the cache does not have
    };
    using Listener = std::function<void(Event, const PlaneTracker &)>;

    explicit PlaneTracker(std::shared_ptr<const PlaneCache> cache,
                          std::chrono::seconds position_ttl = PlaneCache::kDefaultTtl);

    /// My station and the effective earth radius (6371 km × k) for the
    /// elevation angle; nullopt: unknown (no look). Recomputes the look.
    void setStation(std::optional<track::Station> station, double radius_km);
    [[nodiscard]] const std::optional<track::Station> &station() const noexcept { return m_station; }
    [[nodiscard]] double radiusKm() const noexcept { return m_radius_km; }

    /// Track the plane \p hex from now on, read at \p at. Returns false (and
    /// tracks nothing) if the cache has no position for it.
    bool track(const std::string &hex, Clock::time_point at);
    /// Stop tracking (no-op when idle); a lost plane is forgotten.
    void stop();
    /// Read the tracked plane again at \p at. If the cache no longer has it,
    /// tracking stops with Event::Lost.
    void update(Clock::time_point at);

    [[nodiscard]] State state() const noexcept { return m_state; }
    [[nodiscard]] bool isTracking() const noexcept { return m_state == State::Tracking; }
    /// The tracked plane's hex, empty unless tracking.
    [[nodiscard]] const std::string &hex() const noexcept;
    /// The newest values while tracking.
    [[nodiscard]] const std::optional<TrackedPlane> &current() const noexcept { return m_current; }
    /// The last values of the plane that was lost (state() == Lost).
    [[nodiscard]] const std::optional<TrackedPlane> &lost() const noexcept { return m_lost; }

    /// Called after every change, on the thread that made it.
    std::size_t addListener(Listener listener);
    void removeListener(std::size_t id);

private:
    [[nodiscard]] TrackedPlane valuesFor(PlaneInfo plane, Clock::time_point at) const;
    void notify(Event event) const;

    std::shared_ptr<const PlaneCache> m_cache;
    std::chrono::seconds m_ttl;
    std::optional<track::Station> m_station;
    double m_radius_km = geo::kEarthRadiusKm;
    State m_state = State::Idle;
    std::string m_hex;
    std::optional<TrackedPlane> m_current;
    std::optional<TrackedPlane> m_lost;
    std::vector<std::pair<std::size_t, Listener>> m_listeners;
    std::size_t m_next_listener = 1;
};

} // namespace jetsked::aircraft
