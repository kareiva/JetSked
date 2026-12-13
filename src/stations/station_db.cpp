// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/stations/station_db.h"

#include "jetsked/core/callsign.h"
#include "jetsked/core/maidenhead.h"

#include <QCoreApplication>
#include <QDir>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

namespace jetsked::stations {

namespace {

// Upstream's CREATE TABLE statements (StationDatabase.cs), with LastUpdated as
// INTEGER (64-bit; AGENTS.md §4.6) and Lat/Lon as REAL doubles (D25).
const std::array<Migration, 1> &migrations()
{
    static const std::array<Migration, 1> steps{Migration{
        .version = 1,
        .sql = QStringLiteral(
            "CREATE TABLE Location (Call TEXT NOT NULL DEFAULT '', Loc TEXT NOT NULL DEFAULT '', Lat REAL, "
            "Lon REAL, Source INT32, Hits INT32, LastUpdated INTEGER, PRIMARY KEY (Call, Loc));"
            "CREATE TABLE QRV (Call TEXT NOT NULL DEFAULT '', Loc TEXT NOT NULL DEFAULT '', "
            "Band INT32 NOT NULL DEFAULT 0, AntennaHeight REAL, AntennaGain REAL, Power REAL, "
            "LastUpdated INTEGER, PRIMARY KEY (Call, Loc, Band));"
            "CREATE TABLE Table_last_updated (TableName TEXT PRIMARY KEY NOT NULL, LastUpdated INTEGER "
            "DEFAULT 0)"),
    }};
    return steps;
}

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::stations", text);
}

std::unexpected<Error> sqlFail(const QSqlQuery &q)
{
    return fail(tr("station database: %1").arg(q.lastError().text()));
}

std::string upperTrimmed(std::string_view s)
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0)
        s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0)
        s.remove_suffix(1);
    std::string out(s);
    std::ranges::transform(out, out.begin(), [](char c) {
        return static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    });
    return out;
}

QString q(std::string_view s)
{
    return QString::fromUtf8(s.data(), static_cast<qsizetype>(s.size()));
}

std::string qrvLoc(std::string_view loc)
{
    return std::string(loc.substr(0, 6)); // upstream: Loc.Substring(0, 6), which threw below 6 (D25)
}

Timestamp fromUnix(const QVariant &v)
{
    return Timestamp{std::chrono::seconds{v.toLongLong()}};
}

qint64 toUnix(Timestamp t)
{
    return static_cast<qint64>(t.time_since_epoch().count());
}

Location readLocation(const QSqlQuery &r)
{
    const int src = r.value(4).toInt();
    return Location{.call = r.value(0).toString().toStdString(),
                    .loc = r.value(1).toString().toStdString(),
                    .position = {.lat_deg = r.value(2).toDouble(), .lon_deg = r.value(3).toDouble()},
                    .source = (src >= 0 && src <= 3) ? static_cast<GeoSource>(src) : GeoSource::Unknown,
                    .hits = r.value(5).toInt(),
                    .last_updated = fromUnix(r.value(6))};
}

Qrv readQrv(const QSqlQuery &r)
{
    return Qrv{.call = r.value(0).toString().toStdString(),
               .loc = r.value(1).toString().toStdString(),
               .band = static_cast<Band>(r.value(2).toInt()),
               .antenna_height_m = r.value(3).toDouble(),
               .antenna_gain_dbi = r.value(4).toDouble(),
               .power_w = r.value(5).toDouble(),
               .last_updated = fromUnix(r.value(6))};
}

constexpr QLatin1StringView kLocationCols{"Call, Loc, Lat, Lon, Source, Hits, LastUpdated"};
constexpr QLatin1StringView kQrvCols{"Call, Loc, Band, AntennaHeight, AntennaGain, Power, LastUpdated"};

Result<std::vector<Location>> selectLocations(const QSqlDatabase &db, const QString &where_order,
                                              const std::vector<std::pair<QString, QVariant>> &binds)
{
    QSqlQuery r(db);
    r.prepare(QStringLiteral("SELECT %1 FROM Location %2").arg(kLocationCols, where_order));
    for (const auto &[k, v] : binds)
        r.bindValue(k, v);
    if (!r.exec())
        return sqlFail(r);
    std::vector<Location> out;
    while (r.next())
        out.push_back(readLocation(r));
    return out;
}

} // namespace

std::string normalizedCall(std::string_view call)
{
    const std::string c = upperTrimmed(call);
    return callsign::isValid(c) ? c : std::string{};
}

std::string normalizedLoc(std::string_view loc)
{
    const std::string l = upperTrimmed(loc);
    return maidenhead::isValid(l) ? l : std::string{};
}

std::optional<Location> locationFromLoc(std::string_view call, std::string_view loc, Timestamp now)
{
    const std::string c = normalizedCall(call);
    const std::string l = normalizedLoc(loc);
    if (c.empty() || l.empty())
        return std::nullopt;
    const auto centre = maidenhead::toLatLon(l);
    if (!centre)
        return std::nullopt;
    return Location{.call = c,
                    .loc = l,
                    .position = *centre,
                    .source = GeoSource::FromLoc,
                    .hits = 0,
                    .last_updated = now};
}

std::optional<Location> locationFromPosition(std::string_view call, const geo::GeoPoint &p, Timestamp now)
{
    const std::string c = normalizedCall(call);
    if (c.empty() || !geo::isValid(p))
        return std::nullopt;
    const auto l = maidenhead::fromLatLon(p, false, 3);
    if (!l)
        return std::nullopt;
    return Location{
        .call = c, .loc = *l, .position = p, .source = GeoSource::FromUser, .hits = 0, .last_updated = now};
}

// port of StationDatabase.QRVGetDefaultAntennaHeight/Gain/Power
Qrv defaultQrv(std::string_view call, std::string_view loc, Band band)
{
    Qrv out{.call = upperTrimmed(call),
            .loc = qrvLoc(upperTrimmed(loc)),
            .band = band,
            .antenna_height_m = 10.0,
            .antenna_gain_dbi = 0.0,
            .power_w = 0.0,
            .last_updated = {}};
    const auto set = [&out](double gain_dbi, double power_w) {
        out.antenna_gain_dbi = gain_dbi;
        out.power_w = power_w;
    };
    switch (band) {
    case Band::B50M: set(3.0, 100.0); break;
    case Band::B70M: set(6.0, 100.0); break;
    case Band::B144M: set(12.0, 100.0); break;
    case Band::B432M: set(15.0, 100.0); break;
    case Band::B1_2G: set(18.0, 50.0); break;
    case Band::B2_3G: set(20.0, 20.0); break;
    case Band::B3_4G: set(22.0, 15.0); break;
    case Band::B5_7G: set(25.0, 10.0); break;
    case Band::B10G: set(30.0, 5.0); break;
    case Band::B24G: set(40.0, 0.2); break;
    case Band::B47G: set(42.0, 0.05); break;
    case Band::B76G: set(45.0, 0.01); break;
    case Band::None:
    case Band::All: break; // 0 dBi, 0 W as upstream
    }
    return out;
}

QString StationDatabase::defaultFile(const QString &data_dir)
{
    return QDir(data_dir).filePath(QStringLiteral("stations.db3"));
}

Result<StationDatabase> StationDatabase::open(const QString &file)
{
    if (!QDir().mkpath(QFileInfo(file).absolutePath()))
        return fail(tr("cannot create the directory of %1").arg(file));
    auto db = Database::open(file, migrations());
    if (!db)
        return std::unexpected(db.error());
    return StationDatabase(std::move(*db));
}

Result<std::optional<Location>> StationDatabase::find(std::string_view call) const
{
    auto rows = selectLocations(
        m_db.handle(), QStringLiteral("WHERE Call = :call ORDER BY LastUpdated DESC, rowid DESC LIMIT 1"),
        {{QStringLiteral(":call"), q(upperTrimmed(call))}});
    if (!rows)
        return std::unexpected(rows.error());
    return rows->empty() ? std::optional<Location>{} : std::optional(rows->front());
}

Result<std::optional<Location>> StationDatabase::find(std::string_view call, std::string_view loc) const
{
    auto rows = selectLocations(
        m_db.handle(), QStringLiteral("WHERE Call = :call AND Loc = :loc"),
        {{QStringLiteral(":call"), q(upperTrimmed(call))}, {QStringLiteral(":loc"), q(upperTrimmed(loc))}});
    if (!rows)
        return std::unexpected(rows.error());
    return rows->empty() ? std::optional<Location>{} : std::optional(rows->front());
}

Result<std::vector<Location>> StationDatabase::findAll(std::string_view call) const
{
    return selectLocations(m_db.handle(),
                           QStringLiteral("WHERE Call = :call ORDER BY LastUpdated DESC, rowid DESC"),
                           {{QStringLiteral(":call"), q(upperTrimmed(call))}});
}

Result<std::vector<Location>> StationDatabase::all() const
{
    return selectLocations(m_db.handle(), QStringLiteral("ORDER BY Call, Loc"), {});
}

Result<void> StationDatabase::put(const Location &l)
{
    QSqlQuery r(m_db.handle());
    r.prepare(QStringLiteral(
                  "INSERT OR REPLACE INTO Location (%1) VALUES (:call, :loc, :lat, :lon, :src, :hits, :t)")
                  .arg(kLocationCols));
    r.bindValue(QStringLiteral(":call"), q(l.call));
    r.bindValue(QStringLiteral(":loc"), q(l.loc));
    r.bindValue(QStringLiteral(":lat"), l.position.lat_deg);
    r.bindValue(QStringLiteral(":lon"), l.position.lon_deg);
    r.bindValue(QStringLiteral(":src"), static_cast<int>(l.source));
    r.bindValue(QStringLiteral(":hits"), l.hits);
    r.bindValue(QStringLiteral(":t"), toUnix(l.last_updated));
    if (!r.exec())
        return sqlFail(r);
    return {};
}

// port of StationDatabase.LocationFindOrCreate
Result<Location> StationDatabase::findOrCreate(std::string_view call, std::string_view loc, Timestamp now)
{
    const auto fresh = locationFromLoc(call, loc, now);
    if (!fresh)
        return fail(tr("invalid callsign or locator"));
    auto found = find(fresh->call, fresh->loc);
    if (!found)
        return std::unexpected(found.error());
    if (*found)
        return **found;
    if (auto ok = put(*fresh); !ok)
        return std::unexpected(ok.error());
    return *fresh;
}

// port of StationDatabase.LocationFindOrUpdateOrCreate
Result<Location> StationDatabase::findOrUpdateOrCreate(std::string_view call, const geo::GeoPoint &p,
                                                       Timestamp now)
{
    const auto fresh = locationFromPosition(call, p, now);
    if (!fresh)
        return fail(tr("invalid callsign or position"));
    auto found = find(fresh->call, fresh->loc);
    if (!found)
        return std::unexpected(found.error());
    if (*found && (*found)->position == p)
        return **found;
    Location l = *found ? **found : *fresh;
    l.position = p;
    l.last_updated = now;
    if (auto ok = put(l); !ok)
        return std::unexpected(ok.error());
    return l;
}

// port of StationDatabase.LocationInsertOrUpdateIfNewer
Result<bool> StationDatabase::insertOrUpdateIfNewer(const Location &l)
{
    auto found = find(l.call, l.loc);
    if (!found)
        return std::unexpected(found.error());
    if (*found && (*found)->last_updated >= l.last_updated)
        return false;
    if (auto ok = put(l); !ok)
        return std::unexpected(ok.error());
    return true;
}

Result<int> StationDatabase::remove(std::string_view call, std::string_view loc)
{
    const QString c = q(upperTrimmed(call));
    const QString l = q(upperTrimmed(loc));
    const QString where = loc.empty() ? QStringLiteral("WHERE Call = :call")
                                      : QStringLiteral("WHERE Call = :call AND Loc = :loc");
    QSqlDatabase db = m_db.handle();
    if (!db.transaction())
        return fail(tr("station database: %1").arg(db.lastError().text()));
    QSqlQuery r(db);
    r.prepare(QStringLiteral("DELETE FROM Location %1").arg(where));
    r.bindValue(QStringLiteral(":call"), c);
    if (!loc.empty())
        r.bindValue(QStringLiteral(":loc"), l);
    if (!r.exec()) {
        db.rollback();
        return sqlFail(r);
    }
    const int removed = r.numRowsAffected();
    QSqlQuery rq(db);
    // QRV rows hold the first 6 characters of the locator
    rq.prepare(QStringLiteral("DELETE FROM QRV %1").arg(where));
    rq.bindValue(QStringLiteral(":call"), c);
    if (!loc.empty())
        rq.bindValue(QStringLiteral(":loc"), q(qrvLoc(upperTrimmed(loc))));
    if (!rq.exec()) {
        db.rollback();
        return sqlFail(rq);
    }
    if (!db.commit())
        return fail(tr("station database: %1").arg(db.lastError().text()));
    return removed;
}

Result<long long> StationDatabase::locationCount() const
{
    QSqlQuery r(m_db.handle());
    if (!r.exec(QStringLiteral("SELECT COUNT(*) FROM Location")) || !r.next())
        return sqlFail(r);
    return r.value(0).toLongLong();
}

Result<std::optional<Qrv>> StationDatabase::findQrv(std::string_view call, std::string_view loc,
                                                    Band band) const
{
    QSqlQuery r(m_db.handle());
    // port of QRVFind(band, qrv): an empty locator matches any
    r.prepare(
        QStringLiteral(
            "SELECT %1 FROM QRV WHERE Call = :call AND Band = :band %2 ORDER BY LastUpdated DESC LIMIT 1")
            .arg(kQrvCols, loc.empty() ? QString() : QStringLiteral("AND Loc = :loc")));
    r.bindValue(QStringLiteral(":call"), q(upperTrimmed(call)));
    r.bindValue(QStringLiteral(":band"), static_cast<int>(band));
    if (!loc.empty())
        r.bindValue(QStringLiteral(":loc"), q(qrvLoc(upperTrimmed(loc))));
    if (!r.exec())
        return sqlFail(r);
    if (!r.next())
        return std::optional<Qrv>{};
    return std::optional(readQrv(r));
}

// port of StationDatabase.QRVFindOrCreateDefault (the default is not stored)
Result<Qrv> StationDatabase::qrvOrDefault(std::string_view call, std::string_view loc, Band band) const
{
    auto found = findQrv(call, loc, band);
    if (!found)
        return std::unexpected(found.error());
    return *found ? **found : defaultQrv(call, loc, band);
}

Result<std::vector<Qrv>> StationDatabase::qrvs(std::string_view call, std::string_view loc) const
{
    QSqlQuery r(m_db.handle());
    r.prepare(QStringLiteral("SELECT %1 FROM QRV WHERE Call = :call %2 ORDER BY Loc, Band")
                  .arg(kQrvCols, loc.empty() ? QString() : QStringLiteral("AND Loc = :loc")));
    r.bindValue(QStringLiteral(":call"), q(upperTrimmed(call)));
    if (!loc.empty())
        r.bindValue(QStringLiteral(":loc"), q(qrvLoc(upperTrimmed(loc))));
    if (!r.exec())
        return sqlFail(r);
    std::vector<Qrv> out;
    while (r.next())
        out.push_back(readQrv(r));
    return out;
}

Result<void> StationDatabase::putQrv(const Qrv &qrv)
{
    const std::string c = normalizedCall(qrv.call);
    const std::string l = normalizedLoc(qrv.loc);
    if (c.empty() || l.empty() || qrv.band == Band::None || qrv.band == Band::All)
        return fail(tr("invalid callsign, locator or band"));
    if (!(qrv.antenna_height_m >= 0.0) || !std::isfinite(qrv.antenna_gain_dbi) || !(qrv.power_w >= 0.0))
        return fail(tr("invalid antenna height, gain or power"));
    QSqlQuery r(m_db.handle());
    r.prepare(QStringLiteral("INSERT OR REPLACE INTO QRV (%1) VALUES (:call, :loc, :band, :h, :g, :p, :t)")
                  .arg(kQrvCols));
    r.bindValue(QStringLiteral(":call"), q(c));
    r.bindValue(QStringLiteral(":loc"), q(qrvLoc(l)));
    r.bindValue(QStringLiteral(":band"), static_cast<int>(qrv.band));
    r.bindValue(QStringLiteral(":h"), qrv.antenna_height_m);
    r.bindValue(QStringLiteral(":g"), qrv.antenna_gain_dbi);
    r.bindValue(QStringLiteral(":p"), qrv.power_w);
    r.bindValue(QStringLiteral(":t"), toUnix(qrv.last_updated));
    if (!r.exec())
        return sqlFail(r);
    return {};
}

Result<long long> StationDatabase::qrvCount() const
{
    QSqlQuery r(m_db.handle());
    if (!r.exec(QStringLiteral("SELECT COUNT(*) FROM QRV")) || !r.next())
        return sqlFail(r);
    return r.value(0).toLongLong();
}

} // namespace jetsked::stations
