// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/aircraft/plane_tracker.h"

#include <algorithm>
#include <utility>

namespace jetsked::aircraft {

PlaneTracker::PlaneTracker(std::shared_ptr<const PlaneCache> cache, std::chrono::seconds position_ttl)
    : m_cache(std::move(cache)), m_ttl(position_ttl)
{}

void PlaneTracker::setStation(std::optional<track::Station> station, double radius_km)
{
    m_station = station;
    m_radius_km = radius_km;
    if (m_state != State::Tracking || !m_current)
        return;
    m_current = valuesFor(m_current->plane, m_current->at);
    notify(Event::Updated);
}

bool PlaneTracker::track(const std::string &hex, Clock::time_point at)
{
    // port of gm_Main_OnMarkerClick (select) and bw_Track_DoWork (Planes.Get)
    auto plane = m_cache && !hex.empty() ? m_cache->get(hex, at, m_ttl) : std::nullopt;
    if (!plane) {
        stop();
        return false;
    }
    m_state = State::Tracking;
    m_hex = hex;
    m_lost.reset();
    m_current = valuesFor(std::move(*plane), at);
    notify(Event::Started);
    return true;
}

void PlaneTracker::stop()
{
    const bool was_active = m_state != State::Idle;
    m_state = State::Idle;
    m_hex.clear();
    m_current.reset();
    m_lost.reset();
    if (was_active)
        notify(Event::Stopped);
}

void PlaneTracker::update(Clock::time_point at)
{
    if (m_state != State::Tracking)
        return;
    auto plane = m_cache ? m_cache->get(m_hex, at, m_ttl) : std::nullopt;
    if (!plane) {
        // port of DrawPlanes: "stop tracking if selected object is lost" (D62:
        // lost means gone from the cache, not merely not drawn)
        m_state = State::Lost;
        m_hex.clear();
        m_lost = std::exchange(m_current, std::nullopt);
        notify(Event::Lost);
        return;
    }
    m_current = valuesFor(std::move(*plane), at);
    notify(Event::Updated);
}

const std::string &PlaneTracker::hex() const noexcept
{
    return m_hex; // cleared whenever the state leaves Tracking
}

std::size_t PlaneTracker::addListener(Listener listener)
{
    const std::size_t id = m_next_listener++;
    m_listeners.emplace_back(id, std::move(listener));
    return id;
}

void PlaneTracker::removeListener(std::size_t id)
{
    std::erase_if(m_listeners, [id](const auto &l) { return l.first == id; });
}

TrackedPlane PlaneTracker::valuesFor(PlaneInfo plane, Clock::time_point at) const
{
    TrackedPlane t{.plane = std::move(plane), .look = std::nullopt, .at = at};
    if (m_station)
        t.look = track::look(*m_station, t.plane.position, t.plane.alt_m, m_radius_km);
    return t;
}

void PlaneTracker::notify(Event event) const
{
    // a listener may add or remove listeners: iterate over a copy
    const auto listeners = m_listeners;
    for (const auto &[id, listener] : listeners)
        if (listener)
            listener(event, *this);
}

} // namespace jetsked::aircraft
