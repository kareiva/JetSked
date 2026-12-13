// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The live planes, keyed by ICAO hex. Thread-safe: feeds insert from their
// workers, the UI and the servers read. Port of
// AirScout.Aircrafts/PlaneInfoCache.cs.

#include "jetsked/core/plane.h"

#include <chrono>
#include <cstddef>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace jetsked::aircraft {

class PlaneCache {
public:
    using Clock = std::chrono::system_clock;

    /// Upstream's Planes_Position_TTL default.
    static constexpr std::chrono::minutes kDefaultTtl{5};

    /// Insert \p p, or replace the stored plane if \p p is newer; the old
    /// report is kept for extrapolation. Returns whether anything changed.
    /// Port of InsertOrUpdateIfNewer.
    bool insertOrUpdateIfNewer(const PlaneInfo &p);
    /// Port of BulkInsertOrUpdateIfNewer; returns the number of changes.
    std::size_t insertOrUpdateIfNewer(std::span<const PlaneInfo> planes);

    bool remove(const std::string &hex);
    /// Drop planes last reported before \p cutoff (upstream never did; the
    /// cache grew for the whole session). Returns the number removed.
    std::size_t removeOlderThan(Clock::time_point cutoff);

    /// The plane, extrapolated to \p at, if it was reported within
    /// [at − ttl, at]. Port of GetAll's estimate (upstream's single-plane
    /// Get differs slightly and is used only by the web server).
    [[nodiscard]] std::optional<PlaneInfo> get(const std::string &hex, Clock::time_point at,
                                               std::chrono::seconds ttl = kDefaultTtl) const;
    /// All planes reported within [at − ttl, at], extrapolated to \p at,
    /// ordered by hex. Port of GetAll.
    [[nodiscard]] std::vector<PlaneInfo> getAll(Clock::time_point at,
                                                std::chrono::seconds ttl = kDefaultTtl) const;

    [[nodiscard]] std::size_t size() const;

    /// The newest report of every plane, as received (not extrapolated);
    /// for combining several feeds into one cache.
    [[nodiscard]] std::vector<PlaneInfo> reports() const;
    void clear();

    /// Direction of travel [deg, 0 = north] from each plane's last two
    /// reported positions, for planes that moved at least \p min_moved_km
    /// between them (closer reports give no usable direction). Keyed by hex.
    [[nodiscard]] std::map<std::string, double, std::less<>> headings(double min_moved_km = 0.05) const;

    /// The extrapolation itself (exposed for tests): alt, track and speed
    /// follow their last rate of change if the result is plausible; the
    /// position moves along the track at the speed. Upstream extrapolated the
    /// track without unwrapping 359° → 1°, which turned it into −717°/s and
    /// was thrown away; JetSked unwraps it (deviation D28).
    [[nodiscard]] static PlaneInfo extrapolate(const PlaneInfo &now, const std::optional<PlaneInfo> &before,
                                               Clock::time_point at);

private:
    struct Entry {
        PlaneInfo current;
        std::optional<PlaneInfo> previous;
    };
    mutable std::mutex m_mutex;
    std::map<std::string, Entry, std::less<>> m_planes;
};

} // namespace jetsked::aircraft
