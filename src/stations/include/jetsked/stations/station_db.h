// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The local station and QRV database (stations.db3), filled only by the
// user (docs/privacy.md). Port of ScoutBase.Stations/StationDatabase.cs,
// Location.cs and QRV.cs with upstream's tables (Location, QRV,
// Table_last_updated). No updater: upstream's StationDatabaseUpdater is not
// ported (deviation D26).

#include "jetsked/core/band.h"
#include "jetsked/core/database.h"
#include "jetsked/core/geo.h"
#include "jetsked/core/result.h"

#include <QString>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace jetsked::stations {

using Clock = std::chrono::system_clock;
using Timestamp = std::chrono::sys_seconds;

/// How a location was obtained. Port of ScoutBase.Core GEOSOURCE; the
/// numbers are stored in the Source column.
enum class GeoSource : std::uint8_t { Unknown = 0, FromLoc = 1, FromUser = 2, FromBest = 3 };

/// One row of the Location table. Port of LocationDesignator.
struct Location {
    std::string call; ///< upper case, trimmed
    std::string loc;  ///< upper case Maidenhead locator (4–10 characters)
    geo::GeoPoint position;
    GeoSource source = GeoSource::Unknown;
    int hits = 0; ///< kept for schema compatibility; upstream never increments it
    Timestamp last_updated;

    bool operator==(const Location &) const = default;
};

/// A station at the centre of a locator (GEOSOURCE.FROMLOC). nullopt for an
/// invalid callsign or locator.
[[nodiscard]] std::optional<Location> locationFromLoc(std::string_view call, std::string_view loc,
                                                      Timestamp now);
/// A station at an exact position (GEOSOURCE.FROMUSER); its locator has 6
/// characters. nullopt for an invalid callsign or position.
[[nodiscard]] std::optional<Location> locationFromPosition(std::string_view call, const geo::GeoPoint &p,
                                                           Timestamp now);

/// One row of the QRV table: what a station runs on one band. Port of QRVDesignator.
struct Qrv {
    std::string call;
    std::string loc; ///< the first 6 characters of the station's locator
    Band band = Band::None;
    double antenna_height_m = 0.0; ///< above ground
    double antenna_gain_dbi = 0.0;
    double power_w = 0.0;
    Timestamp last_updated;

    bool operator==(const Qrv &) const = default;
};

/// Upstream's defaults: 10 m antenna, a band-typical gain and power
/// (StationDatabase.QRVGetDefaultAntennaHeight/Gain/Power).
[[nodiscard]] Qrv defaultQrv(std::string_view call, std::string_view loc, Band band);

/// Upper-cased, trimmed callsign; empty if Callsign.Check rejects it.
[[nodiscard]] std::string normalizedCall(std::string_view call);
/// Upper-cased, trimmed locator; empty if it is invalid.
[[nodiscard]] std::string normalizedLoc(std::string_view loc);

/// A connection to stations.db3. One per thread (AGENTS.md §2).
class StationDatabase {
public:
    /// $XDG_DATA_HOME/jetsked/stations.db3
    [[nodiscard]] static QString defaultFile(const QString &data_dir);
    [[nodiscard]] static Result<StationDatabase> open(const QString &file);

    // --- Location ---------------------------------------------------------

    /// The most recently updated location of \p call (LocationFindLastRecent).
    [[nodiscard]] Result<std::optional<Location>> find(std::string_view call) const;
    [[nodiscard]] Result<std::optional<Location>> find(std::string_view call, std::string_view loc) const;
    /// All locations of \p call, newest first (LocationFindAll).
    [[nodiscard]] Result<std::vector<Location>> findAll(std::string_view call) const;
    /// Every location, ordered by call and locator.
    [[nodiscard]] Result<std::vector<Location>> all() const;

    /// Port of LocationFindOrCreate: the stored row for (call, loc), or a new
    /// one at the locator's centre.
    [[nodiscard]] Result<Location> findOrCreate(std::string_view call, std::string_view loc,
                                                Timestamp now = now_());
    /// Port of LocationFindOrUpdateOrCreate: the row for the call and the
    /// position's 6-character locator, moved to \p p if it differs.
    [[nodiscard]] Result<Location> findOrUpdateOrCreate(std::string_view call, const geo::GeoPoint &p,
                                                        Timestamp now = now_());
    /// Port of LocationInsertOrUpdateIfNewer. Returns whether a row changed.
    [[nodiscard]] Result<bool> insertOrUpdateIfNewer(const Location &l);
    /// Insert or replace unconditionally (the user typed it in).
    [[nodiscard]] Result<void> put(const Location &l);
    /// Delete one location (and its QRV rows), or every location of the call
    /// when \p loc is empty. Returns the number of locations removed.
    [[nodiscard]] Result<int> remove(std::string_view call, std::string_view loc = {});
    [[nodiscard]] Result<long long> locationCount() const;

    // --- QRV --------------------------------------------------------------

    [[nodiscard]] Result<std::optional<Qrv>> findQrv(std::string_view call, std::string_view loc,
                                                     Band band) const;
    /// The stored QRV, or upstream's default (QRVFindOrCreateDefault; the
    /// default is not stored).
    [[nodiscard]] Result<Qrv> qrvOrDefault(std::string_view call, std::string_view loc, Band band) const;
    /// All QRV rows of a station; an empty \p loc matches every locator.
    [[nodiscard]] Result<std::vector<Qrv>> qrvs(std::string_view call, std::string_view loc = {}) const;
    [[nodiscard]] Result<void> putQrv(const Qrv &q);
    [[nodiscard]] Result<long long> qrvCount() const;

private:
    explicit StationDatabase(Database db) : m_db(std::move(db)) {}
    static Timestamp now_() { return std::chrono::time_point_cast<std::chrono::seconds>(Clock::now()); }

    Database m_db;
};

} // namespace jetsked::stations
