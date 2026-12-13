// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Recorded plane positions (positions.db3), for history and replay. Port of
// AirScout.AircraftPositions/AircraftPositionDatabase.cs with upstream's
// AircraftPositions table. Alt and Speed are stored in upstream's units
// (feet, knots) and converted here; callers see SI values.

#include "jetsked/core/database.h"
#include "jetsked/core/plane.h"
#include "jetsked/core/result.h"

#include <QString>

#include <chrono>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace jetsked::aircraft {

class PositionDatabase {
public:
    using Clock = std::chrono::system_clock;

    /// $XDG_DATA_HOME/jetsked/positions.db3
    [[nodiscard]] static QString defaultFile(const QString &data_dir);
    [[nodiscard]] static Result<PositionDatabase> open(const QString &file);

    /// Store valid reports (aircraft::isValid) in one transaction; a report
    /// already stored for the same hex and second is kept. Returns the number
    /// of new rows. Port of PlaneInfoBulkInsertOrUpdateIfNewer.
    [[nodiscard]] Result<int> record(std::span<const PlaneInfo> planes);

    /// The latest position of every plane reported within [at − ttl, at],
    /// moved along its track to \p at. Port of AircraftPositionGetAllLatest.
    [[nodiscard]] Result<std::vector<PlaneInfo>> latest(Clock::time_point at, std::chrono::seconds ttl) const;
    /// The track of one plane between two times, oldest first.
    [[nodiscard]] Result<std::vector<PlaneInfo>> byHex(std::string_view hex, Clock::time_point from,
                                                       Clock::time_point to) const;
    /// Port of AircraftPositionBulkDeleteOlderThan; returns the rows removed.
    [[nodiscard]] Result<int> removeOlderThan(Clock::time_point cutoff);
    [[nodiscard]] Result<long long> count() const;
    /// The time span covered, if any rows exist.
    [[nodiscard]] Result<std::optional<std::pair<Clock::time_point, Clock::time_point>>> span() const;

private:
    explicit PositionDatabase(Database db) : m_db(std::move(db)) {}
    Database m_db;
};

} // namespace jetsked::aircraft
