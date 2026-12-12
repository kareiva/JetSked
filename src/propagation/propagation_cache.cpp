// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/propagation/propagation_cache.h"

#include <QCoreApplication>
#include <QDir>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <array>

namespace jetsked::propagation {

namespace {

// Upstream's CREATE TABLE statements (PropagationDatabase.cs), with LastUpdated
// as INTEGER (64-bit in SQLite; AGENTS.md §4.6).
const std::array<Migration, 1> &migrations()
{
    static const std::array<Migration, 1> steps{Migration{
        .version = 1,
        .sql = QStringLiteral(
            "CREATE TABLE PropagationPath (Lat1 DOUBLE NOT NULL DEFAULT 0, Lon1 DOUBLE NOT NULL DEFAULT 0, "
            "h1 DOUBLE NOT NULL DEFAULT 0, Lat2 DOUBLE NOT NULL DEFAULT 0, Lon2 DOUBLE NOT NULL DEFAULT 0, "
            "h2 DOUBLE NOT NULL DEFAULT 0, QRG DOUBLE NOT NULL DEFAULT 0, Radius DOUBLE NOT NULL DEFAULT 0, "
            "F1_Clearance DOUBLE NOT NULL DEFAULT 0, StepWidth DOUBLE NOT NULL DEFAULT 0, Eps1_Min DOUBLE, "
            "Eps2_Min DOUBLE, LastUpdated INTEGER, "
            "PRIMARY KEY (Lat1, Lon1, h1, Lat2, Lon2, h2, QRG, Radius, F1_Clearance, StepWidth));"
            "CREATE TABLE PropagationHorizon (Lat DOUBLE NOT NULL DEFAULT 0, Lon DOUBLE NOT NULL DEFAULT 0, "
            "h DOUBLE NOT NULL DEFAULT 0, Dist DOUBLE NOT NULL DEFAULT 0, QRG DOUBLE NOT NULL DEFAULT 0, "
            "Radius DOUBLE NOT NULL DEFAULT 0, F1_Clearance DOUBLE NOT NULL DEFAULT 0, "
            "StepWidth DOUBLE NOT NULL DEFAULT 0, Horizon BLOB, LastUpdated INTEGER, "
            "PRIMARY KEY (Lat, Lon, h, Dist, QRG, Radius, F1_Clearance, StepWidth))"),
    }};
    return steps;
}

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::propagation", text);
}

std::unexpected<Error> sqlFail(const QSqlQuery &q)
{
    return fail(tr("propagation cache: %1").arg(q.lastError().text()));
}

void bindPathKey(QSqlQuery &q, const PropagationPath::Endpoints &e, const PropagationPath::Settings &s)
{
    q.bindValue(QStringLiteral(":lat1"), e.p1.lat_deg);
    q.bindValue(QStringLiteral(":lon1"), e.p1.lon_deg);
    q.bindValue(QStringLiteral(":h1"), e.h1_m);
    q.bindValue(QStringLiteral(":lat2"), e.p2.lat_deg);
    q.bindValue(QStringLiteral(":lon2"), e.p2.lon_deg);
    q.bindValue(QStringLiteral(":h2"), e.h2_m);
    q.bindValue(QStringLiteral(":qrg"), s.qrg_ghz);
    q.bindValue(QStringLiteral(":radius"), s.radius_km);
    q.bindValue(QStringLiteral(":f1"), s.f1_clearance);
    q.bindValue(QStringLiteral(":step"), s.step_m);
}

void bindHorizonKey(QSqlQuery &q, const HorizonKey &k)
{
    q.bindValue(QStringLiteral(":lat"), k.position.lat_deg);
    q.bindValue(QStringLiteral(":lon"), k.position.lon_deg);
    q.bindValue(QStringLiteral(":h"), k.h_m);
    q.bindValue(QStringLiteral(":dist"), k.dist_km);
    q.bindValue(QStringLiteral(":qrg"), k.qrg_ghz);
    q.bindValue(QStringLiteral(":radius"), k.radius_km);
    q.bindValue(QStringLiteral(":f1"), k.f1_clearance);
    q.bindValue(QStringLiteral(":step"), k.step_m);
}

constexpr QLatin1StringView kPathWhere{"Lat1 = :lat1 AND Lon1 = :lon1 AND h1 = :h1 AND Lat2 = :lat2 AND Lon2 "
                                       "= :lon2 AND h2 = :h2 AND QRG = :qrg "
                                       "AND Radius = :radius AND F1_Clearance = :f1 AND StepWidth = :step"};
constexpr QLatin1StringView kHorizonWhere{
    "Lat = :lat AND Lon = :lon AND h = :h AND Dist = :dist AND QRG = :qrg "
    "AND Radius = :radius AND F1_Clearance = :f1 AND StepWidth = :step"};

} // namespace

QString cacheFile(const QString &data_dir, elevation::Model model)
{
    return QDir(data_dir).filePath(QStringLiteral("propagation/") +
                                   QString::fromLatin1(elevation::model::name(model)) +
                                   QStringLiteral(".db3"));
}

PropagationCache::PropagationCache(Database db) : m_db(std::move(db)) {}

Result<PropagationCache> PropagationCache::open(const QString &file)
{
    auto db = Database::open(file, migrations());
    if (!db)
        return std::unexpected(db.error());
    return PropagationCache(std::move(*db));
}

Result<std::optional<PropagationCache::CachedPath>>
PropagationCache::findPath(const PropagationPath::Endpoints &ends,
                           const PropagationPath::Settings &settings) const
{
    QSqlQuery q(m_db.handle());
    q.prepare(QStringLiteral("SELECT Eps1_Min, Eps2_Min, LastUpdated FROM PropagationPath WHERE %1")
                  .arg(kPathWhere));
    bindPathKey(q, ends, settings);
    if (!q.exec())
        return sqlFail(q);
    if (!q.next())
        return std::optional<CachedPath>{};
    return std::optional<CachedPath>{CachedPath{
        .eps = {.eps1_min_rad = q.value(0).toDouble(), .eps2_min_rad = q.value(1).toDouble()},
        .last_updated = std::chrono::sys_seconds{std::chrono::seconds{q.value(2).toLongLong()}},
    }};
}

Result<void> PropagationCache::storePath(const PropagationPath &path, std::chrono::sys_seconds last_updated)
{
    if (!path.isValid())
        return {};
    QSqlQuery q(m_db.handle());
    q.prepare(QStringLiteral(
        "INSERT INTO PropagationPath (Lat1, Lon1, h1, Lat2, Lon2, h2, QRG, Radius, F1_Clearance, StepWidth, "
        "Eps1_Min, Eps2_Min, LastUpdated) VALUES (:lat1, :lon1, :h1, :lat2, :lon2, :h2, :qrg, :radius, :f1, "
        ":step, :eps1, :eps2, :updated) "
        "ON CONFLICT (Lat1, Lon1, h1, Lat2, Lon2, h2, QRG, Radius, F1_Clearance, StepWidth) DO UPDATE SET "
        "Eps1_Min = excluded.Eps1_Min, Eps2_Min = excluded.Eps2_Min, LastUpdated = excluded.LastUpdated "
        "WHERE excluded.LastUpdated > PropagationPath.LastUpdated"));
    bindPathKey(q, path.endpoints(), path.settings());
    q.bindValue(QStringLiteral(":eps1"), path.epsilonMin().eps1_min_rad);
    q.bindValue(QStringLiteral(":eps2"), path.epsilonMin().eps2_min_rad);
    q.bindValue(QStringLiteral(":updated"), static_cast<qlonglong>(last_updated.time_since_epoch().count()));
    if (!q.exec())
        return sqlFail(q);
    return {};
}

Result<std::optional<QByteArray>> PropagationCache::findHorizon(const HorizonKey &key) const
{
    QSqlQuery q(m_db.handle());
    q.prepare(QStringLiteral("SELECT Horizon FROM PropagationHorizon WHERE %1").arg(kHorizonWhere));
    bindHorizonKey(q, key);
    if (!q.exec())
        return sqlFail(q);
    if (!q.next())
        return std::optional<QByteArray>{};
    return std::optional<QByteArray>{q.value(0).toByteArray()};
}

Result<void> PropagationCache::storeHorizon(const HorizonKey &key, const QByteArray &blob,
                                            std::chrono::sys_seconds last_updated)
{
    QSqlQuery q(m_db.handle());
    q.prepare(QStringLiteral(
        "INSERT INTO PropagationHorizon (Lat, Lon, h, Dist, QRG, Radius, F1_Clearance, StepWidth, Horizon, "
        "LastUpdated) VALUES (:lat, :lon, :h, :dist, :qrg, :radius, :f1, :step, :blob, :updated) "
        "ON CONFLICT (Lat, Lon, h, Dist, QRG, Radius, F1_Clearance, StepWidth) DO UPDATE SET "
        "Horizon = excluded.Horizon, LastUpdated = excluded.LastUpdated "
        "WHERE excluded.LastUpdated > PropagationHorizon.LastUpdated"));
    bindHorizonKey(q, key);
    q.bindValue(QStringLiteral(":blob"), blob);
    q.bindValue(QStringLiteral(":updated"), static_cast<qlonglong>(last_updated.time_since_epoch().count()));
    if (!q.exec())
        return sqlFail(q);
    return {};
}

Result<std::int64_t> PropagationCache::pathCount() const
{
    QSqlQuery q(m_db.handle());
    if (!q.exec(QStringLiteral("SELECT COUNT(*) FROM PropagationPath")) || !q.next())
        return sqlFail(q);
    return q.value(0).toLongLong();
}

} // namespace jetsked::propagation
