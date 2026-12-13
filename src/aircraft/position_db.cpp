// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/aircraft/position_db.h"

#include "jetsked/aircraft/plane_checker.h"
#include "jetsked/core/geo.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <array>

namespace jetsked::aircraft {

namespace {

constexpr double kFtPerM = 1.0 / 0.3048;
constexpr double kKtPerMps = 3600.0 / 1852.0;

// Upstream's CREATE TABLE and indexes (AircraftPositionDatabase.cs), with
// LastUpdated as INTEGER (64-bit; AGENTS.md §4.6).
const std::array<Migration, 1> &migrations()
{
    static const std::array<Migration, 1> steps{Migration{
        .version = 1,
        .sql = QStringLiteral(
            "CREATE TABLE AircraftPositions (Hex TEXT NOT NULL DEFAULT '', Call TEXT NOT NULL DEFAULT '', "
            "Lat DOUBLE, Lon DOUBLE, Alt DOUBLE, Track DOUBLE, Speed DOUBLE, "
            "LastUpdated INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (Hex, LastUpdated));"
            "CREATE INDEX idx_AircraftPositions_Hex ON AircraftPositions (Hex);"
            "CREATE INDEX idx_AircraftPositions_Call ON AircraftPositions (Call);"
            "CREATE INDEX idx_AircraftPositions_LastUpdated ON AircraftPositions (LastUpdated)"),
    }};
    return steps;
}

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::aircraft", text);
}

std::unexpected<Error> sqlFail(const QSqlQuery &q)
{
    return fail(tr("position database: %1").arg(q.lastError().text()));
}

qint64 unixSeconds(PositionDatabase::Clock::time_point t)
{
    return std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count();
}

PositionDatabase::Clock::time_point fromUnix(qint64 s)
{
    return PositionDatabase::Clock::time_point{std::chrono::seconds{s}};
}

constexpr QLatin1StringView kCols{"Hex, Call, Lat, Lon, Alt, Track, Speed, LastUpdated"};

PlaneInfo readRow(const QSqlQuery &r)
{
    PlaneInfo p;
    p.hex = r.value(0).toString().toStdString();
    p.call = r.value(1).toString().toStdString();
    p.position = {.lat_deg = r.value(2).toDouble(), .lon_deg = r.value(3).toDouble()};
    p.alt_m = r.value(4).toDouble() / kFtPerM;
    p.track_deg = r.value(5).toDouble();
    p.speed_mps = r.value(6).toDouble() / kKtPerMps;
    p.time = fromUnix(r.value(7).toLongLong());
    return p;
}

} // namespace

QString PositionDatabase::defaultFile(const QString &data_dir)
{
    return QDir(data_dir).filePath(QStringLiteral("positions.db3"));
}

Result<PositionDatabase> PositionDatabase::open(const QString &file)
{
    if (!QDir().mkpath(QFileInfo(file).absolutePath()))
        return fail(tr("cannot create the directory of %1").arg(file));
    auto db = Database::open(file, migrations());
    if (!db)
        return std::unexpected(db.error());
    return PositionDatabase(std::move(*db));
}

// port of AircraftPositionDatabase.PlaneInfoBulkInsertOrUpdateIfNewer
Result<int> PositionDatabase::record(std::span<const PlaneInfo> planes)
{
    QSqlDatabase db = m_db.handle();
    if (!db.transaction())
        return fail(tr("position database: %1").arg(db.lastError().text()));
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT OR IGNORE INTO AircraftPositions (%1) VALUES (?, ?, ?, ?, ?, ?, ?, ?)")
                  .arg(kCols));
    int added = 0;
    for (const PlaneInfo &p : planes) {
        if (!isValid(p))
            continue;
        q.addBindValue(QString::fromStdString(normalizedHex(p.hex).value_or(std::string{})));
        q.addBindValue(QString::fromStdString(normalizedCall(p.call).value_or(std::string{})));
        q.addBindValue(p.position.lat_deg);
        q.addBindValue(p.position.lon_deg);
        q.addBindValue(p.alt_m * kFtPerM);
        q.addBindValue(p.track_deg);
        q.addBindValue(p.speed_mps * kKtPerMps);
        q.addBindValue(unixSeconds(p.time));
        if (!q.exec()) {
            db.rollback();
            return sqlFail(q);
        }
        added += q.numRowsAffected() > 0 ? 1 : 0;
    }
    if (!db.commit())
        return fail(tr("position database: %1").arg(db.lastError().text()));
    return added;
}

// port of AircraftPositionDatabase.AircraftPositionGetAllLatest(at, ttl)
Result<std::vector<PlaneInfo>> PositionDatabase::latest(Clock::time_point at, std::chrono::seconds ttl) const
{
    QSqlQuery q(m_db.handle());
    // SQLite takes the bare columns from the row with the max() value
    q.prepare(QStringLiteral(
        "SELECT Hex, Call, Lat, Lon, Alt, Track, Speed, max(LastUpdated) FROM AircraftPositions "
        "WHERE LastUpdated >= :from AND LastUpdated <= :to GROUP BY Hex ORDER BY Hex"));
    q.bindValue(QStringLiteral(":from"), unixSeconds(at - ttl));
    q.bindValue(QStringLiteral(":to"), unixSeconds(at));
    if (!q.exec())
        return sqlFail(q);
    std::vector<PlaneInfo> out;
    while (q.next()) {
        PlaneInfo p = readRow(q);
        const double hours = std::chrono::duration<double, std::ratio<3600>>(at - p.time).count();
        p.position = geo::destinationPoint(p.position, p.track_deg, p.speed_mps * 3.6 * hours);
        p.time = at;
        out.push_back(std::move(p));
    }
    return out;
}

Result<std::vector<PlaneInfo>> PositionDatabase::byHex(std::string_view hex, Clock::time_point from,
                                                       Clock::time_point to) const
{
    QSqlQuery q(m_db.handle());
    q.prepare(QStringLiteral("SELECT %1 FROM AircraftPositions WHERE Hex = :hex AND LastUpdated >= :from AND "
                             "LastUpdated <= :to ORDER BY LastUpdated")
                  .arg(kCols));
    q.bindValue(QStringLiteral(":hex"), QString::fromStdString(normalizedHex(hex).value_or(std::string{})));
    q.bindValue(QStringLiteral(":from"), unixSeconds(from));
    q.bindValue(QStringLiteral(":to"), unixSeconds(to));
    if (!q.exec())
        return sqlFail(q);
    std::vector<PlaneInfo> out;
    while (q.next())
        out.push_back(readRow(q));
    return out;
}

Result<int> PositionDatabase::removeOlderThan(Clock::time_point cutoff)
{
    QSqlQuery q(m_db.handle());
    q.prepare(QStringLiteral("DELETE FROM AircraftPositions WHERE LastUpdated < :t"));
    q.bindValue(QStringLiteral(":t"), unixSeconds(cutoff));
    if (!q.exec())
        return sqlFail(q);
    return q.numRowsAffected();
}

Result<long long> PositionDatabase::count() const
{
    QSqlQuery q(m_db.handle());
    if (!q.exec(QStringLiteral("SELECT COUNT(*) FROM AircraftPositions")) || !q.next())
        return sqlFail(q);
    return q.value(0).toLongLong();
}

Result<std::optional<std::pair<PositionDatabase::Clock::time_point, PositionDatabase::Clock::time_point>>>
PositionDatabase::span() const
{
    QSqlQuery q(m_db.handle());
    if (!q.exec(
            QStringLiteral("SELECT min(LastUpdated), max(LastUpdated), COUNT(*) FROM AircraftPositions")) ||
        !q.next())
        return sqlFail(q);
    if (q.value(2).toLongLong() == 0)
        return std::nullopt;
    return std::pair{fromUnix(q.value(0).toLongLong()), fromUnix(q.value(1).toLongLong())};
}

} // namespace jetsked::aircraft
