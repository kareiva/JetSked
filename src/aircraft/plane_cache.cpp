// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/aircraft/plane_cache.h"

#include "jetsked/core/geo.h"

#include <cmath>

namespace jetsked::aircraft {

namespace {

// upstream's plausibility bounds for extrapolated values (50000 ft, 700 kt)
constexpr double kMaxExtrapolatedAltM = 15'240.0;
constexpr double kMaxExtrapolatedSpeedMps = 360.1;

double seconds(PlaneCache::Clock::duration d)
{
    return std::chrono::duration<double>(d).count();
}

double wrap360(double deg)
{
    const double d = std::fmod(deg, 360.0);
    return d < 0.0 ? d + 360.0 : d;
}

} // namespace

PlaneInfo PlaneCache::extrapolate(const PlaneInfo &now, const std::optional<PlaneInfo> &before,
                                  Clock::time_point at)
{
    PlaneInfo info = now;
    if (before) {
        const double old_dt = seconds(now.time - before->time);
        const double new_dt = seconds(at - now.time);
        if (old_dt > 0.0 && new_dt > 0.0) {
            const double k = new_dt / old_dt;
            double dtrack = now.track_deg - before->track_deg; // D28: unwrap across north
            if (dtrack > 180.0)
                dtrack -= 360.0;
            else if (dtrack < -180.0)
                dtrack += 360.0;
            const double alt = now.alt_m + ((now.alt_m - before->alt_m) * k);
            const double track = wrap360(now.track_deg + (dtrack * k));
            const double speed = now.speed_mps + ((now.speed_mps - before->speed_mps) * k);
            if (alt > 0.0 && alt < kMaxExtrapolatedAltM && speed > 0.0 && speed < kMaxExtrapolatedSpeedMps) {
                info.alt_m = alt;
                info.track_deg = track;
                info.speed_mps = speed;
            }
        }
    }
    const double dist_km = info.speed_mps * seconds(at - info.time) / 1000.0;
    info.position = geo::destinationPoint(info.position, info.track_deg, dist_km);
    info.time = at;
    return info;
}

bool PlaneCache::insertOrUpdateIfNewer(const PlaneInfo &p)
{
    const std::scoped_lock lock(m_mutex);
    const auto it = m_planes.find(p.hex);
    if (it == m_planes.end()) {
        m_planes.emplace(p.hex, Entry{.current = p, .previous = std::nullopt});
        return true;
    }
    if (p.time <= it->second.current.time)
        return false;
    it->second.previous = it->second.current;
    it->second.current = p;
    return true;
}

std::size_t PlaneCache::insertOrUpdateIfNewer(std::span<const PlaneInfo> planes)
{
    std::size_t n = 0;
    for (const PlaneInfo &p : planes)
        n += insertOrUpdateIfNewer(p) ? 1U : 0U;
    return n;
}

bool PlaneCache::remove(const std::string &hex)
{
    const std::scoped_lock lock(m_mutex);
    return m_planes.erase(hex) > 0;
}

std::size_t PlaneCache::removeOlderThan(Clock::time_point cutoff)
{
    const std::scoped_lock lock(m_mutex);
    return std::erase_if(m_planes, [cutoff](const auto &kv) { return kv.second.current.time < cutoff; });
}

std::optional<PlaneInfo> PlaneCache::get(const std::string &hex, Clock::time_point at,
                                         std::chrono::seconds ttl) const
{
    const std::scoped_lock lock(m_mutex);
    const auto it = m_planes.find(hex);
    if (it == m_planes.end())
        return std::nullopt;
    const Entry &e = it->second;
    if (e.current.time < at - ttl || e.current.time > at)
        return std::nullopt;
    return extrapolate(e.current, e.previous, at);
}

std::vector<PlaneInfo> PlaneCache::getAll(Clock::time_point at, std::chrono::seconds ttl) const
{
    const std::scoped_lock lock(m_mutex);
    std::vector<PlaneInfo> out;
    out.reserve(m_planes.size());
    for (const auto &[hex, e] : m_planes)
        if (e.current.time >= at - ttl && e.current.time <= at)
            out.push_back(extrapolate(e.current, e.previous, at));
    return out;
}

std::map<std::string, double, std::less<>> PlaneCache::headings(double min_moved_km) const
{
    std::map<std::string, double, std::less<>> out;
    const std::scoped_lock lock(m_mutex);
    for (const auto &[hex, e] : m_planes) {
        if (!e.previous)
            continue;
        const auto &from = e.previous->position;
        const auto &to = e.current.position;
        if (geo::distanceKm(from, to) >= min_moved_km)
            out.emplace(hex, geo::bearingDeg(from, to));
    }
    return out;
}

std::vector<PlaneInfo> PlaneCache::reports() const
{
    const std::scoped_lock lock(m_mutex);
    std::vector<PlaneInfo> out;
    out.reserve(m_planes.size());
    for (const auto &[hex, e] : m_planes)
        out.push_back(e.current);
    return out;
}

void PlaneCache::clear()
{
    const std::scoped_lock lock(m_mutex);
    m_planes.clear();
}

std::size_t PlaneCache::size() const
{
    const std::scoped_lock lock(m_mutex);
    return m_planes.size();
}

} // namespace jetsked::aircraft
