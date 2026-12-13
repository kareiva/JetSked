// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Opt-in, client-side download of the tar1090-db aircraft database
// (https://github.com/wiedehopf/tar1090-db, csv branch, based on the database
// maintained by Mictronics). It runs only when the user asks for it: nothing
// in JetSked calls it automatically. The file is never mirrored or bundled
// because its licence is not stated (docs/data-sources.md §3).
//
// Format of aircraft.csv.gz: gzip-compressed text, one aircraft per line,
// ';'-separated, no header:
//   icao;registration;typecode;dbflags;description;year;owner/operator
// Only the first three fields are imported. Owner/operator is never stored.

#include "jetsked/aircraft/aircraft_db.h"
#include "jetsked/core/result.h"

#include <QByteArray>
#include <QString>
#include <QUrl>

#include <cstddef>
#include <functional>
#include <stop_token>
#include <vector>

namespace jetsked::aircraft {

/// https://raw.githubusercontent.com/wiedehopf/tar1090-db/csv/aircraft.csv.gz
[[nodiscard]] QUrl tar1090DbDefaultUrl();

/// The attribution to show wherever tar1090-db data is used.
[[nodiscard]] QString tar1090DbAttribution();

/// Decompresses a gzip member. Fails on corrupt input or if the result
/// would exceed \p max_bytes.
[[nodiscard]] Result<QByteArray> gunzip(const QByteArray &gz, qint64 max_bytes);

struct Tar1090Rows {
    std::vector<AircraftEntry> rows;
    std::size_t skipped = 0; ///< lines without a valid hex
};

/// Parses the decompressed CSV. Every row gets \p stamp as LastUpdated.
[[nodiscard]] Tar1090Rows parseTar1090Csv(const QByteArray &csv, Timestamp stamp);

struct Tar1090Report {
    std::size_t parsed = 0;   ///< valid rows in the file
    std::size_t skipped = 0;  ///< malformed rows
    std::size_t imported = 0; ///< rows inserted or updated
    qint64 bytes = 0;         ///< compressed bytes downloaded
};

class Tar1090Db {
public:
    /// \p url must be https (plain http is accepted only for a loopback
    /// host, for tests). \p target_dir receives aircraft.csv.gz and an
    /// ATTRIBUTION.txt; it is normally $XDG_DATA_HOME/jetsked/tar1090-db.
    Tar1090Db(QUrl url, QString target_dir);

    using Progress = std::function<void(qint64 received, qint64 total)>;

    /// Downloads the file in the calling thread (no running event loop
    /// needed; never call it from the GUI thread), saves it, and imports it
    /// into \p db with mergeAircraft().
    [[nodiscard]] Result<Tar1090Report> fetch(AircraftDatabase &db, const std::stop_token &stop = {},
                                              const Progress &progress = {}) const;

    /// Imports a previously downloaded aircraft.csv.gz from the target directory.
    [[nodiscard]] Result<Tar1090Report> importLocal(AircraftDatabase &db) const;

    /// <target_dir>/aircraft.csv.gz
    [[nodiscard]] QString localFile() const;

    void setTimeoutMs(int ms) noexcept { m_timeout_ms = ms; }

private:
    QUrl m_url;
    QString m_dir;
    int m_timeout_ms = 120'000;
};

} // namespace jetsked::aircraft
