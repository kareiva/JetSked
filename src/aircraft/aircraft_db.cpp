// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/aircraft/aircraft_db.h"

#include "jetsked/aircraft/logging.h"
#include "jetsked/aircraft/plane_checker.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>
#include <array>
#include <cctype>
#include <utility>

namespace jetsked::aircraft {

namespace {

// Upstream's CREATE TABLE statements (AircraftDatabase.cs), with LastUpdated
// as INTEGER (64-bit; AGENTS.md §4.6) and the indices upstream creates.
// tools/aircraftdata/build_aircraftdata.py writes the same schema and sets
// user_version 1; keep the two in step.
const std::array<Migration, 1> &migrations()
{
    static const std::array<Migration, 1> steps{Migration{
        .version = 1,
        .sql = QStringLiteral(
            "CREATE TABLE Aircrafts (Hex TEXT UNIQUE NOT NULL DEFAULT '', Call TEXT NOT NULL DEFAULT '', "
            "Reg TEXT NOT NULL DEFAULT '', TypeCode TEXT, LastUpdated INTEGER, PRIMARY KEY (Hex));"
            "CREATE INDEX idx_Aircrafts_Reg ON Aircrafts (Reg);"
            "CREATE INDEX idx_Aircrafts_Call ON Aircrafts (Call);"
            "CREATE TABLE AircraftTypes (ICAO TEXT NOT NULL DEFAULT '', IATA TEXT NOT NULL DEFAULT '', "
            "Manufacturer TEXT, Model TEXT, Category INT32, LastUpdated INTEGER, PRIMARY KEY (ICAO, IATA));"
            "CREATE INDEX idx_AircraftTypes_ICAO ON AircraftTypes (ICAO);"
            "CREATE INDEX idx_AircraftTypes_IATA ON AircraftTypes (IATA);"
            "CREATE TABLE Airlines (ICAO TEXT NOT NULL DEFAULT '', IATA TEXT NOT NULL DEFAULT '', Airline "
            "TEXT, "
            "Country TEXT, LastUpdated INTEGER, PRIMARY KEY (ICAO, IATA));"
            "CREATE INDEX idx_Airlines_ICAO ON Airlines (ICAO);"
            "CREATE INDEX idx_Airlines_IATA ON Airlines (IATA);"
            "CREATE TABLE Airports (ICAO TEXT NOT NULL DEFAULT '', IATA TEXT NOT NULL DEFAULT '', Lat "
            "DOUBLE, "
            "Lon DOUBLE, Alt DOUBLE, Airport TEXT, Country TEXT, LastUpdated INTEGER, PRIMARY KEY (ICAO, "
            "IATA));"
            "CREATE INDEX idx_Airports_ICAO ON Airports (ICAO);"
            "CREATE INDEX idx_Airports_IATA ON Airports (IATA);"
            "CREATE TABLE AircraftRegistrations (Prefix TEXT NOT NULL DEFAULT '', Country TEXT, Remarks "
            "TEXT, "
            "LastUpdated INTEGER, PRIMARY KEY (Prefix))"),
    }};
    return steps;
}

constexpr QLatin1StringView kAircraftCols{"Hex, Call, Reg, TypeCode, LastUpdated"};
constexpr QLatin1StringView kTypeCols{"ICAO, IATA, Manufacturer, Model, Category, LastUpdated"};
constexpr QLatin1StringView kAirlineCols{"ICAO, IATA, Airline, Country, LastUpdated"};
constexpr QLatin1StringView kAirportCols{"ICAO, IATA, Lat, Lon, Alt, Airport, Country, LastUpdated"};
constexpr QLatin1StringView kPrefixCols{"Prefix, Country, Remarks, LastUpdated"};

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::aircraft", text);
}

std::unexpected<Error> sqlFail(const QSqlQuery &q)
{
    return fail(tr("aircraft database: %1").arg(q.lastError().text()));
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

std::string s(const QVariant &v)
{
    return v.toString().toStdString();
}

/// The normalised hex (plane_checker.h), or "" if invalid.
std::string hexKey(std::string_view hex)
{
    return normalizedHex(hex).value_or(std::string{});
}

Timestamp fromUnix(const QVariant &v)
{
    return Timestamp{std::chrono::seconds{v.toLongLong()}};
}

qint64 toUnix(Timestamp t)
{
    return static_cast<qint64>(t.time_since_epoch().count());
}

PlaneCategory category(const QVariant &v)
{
    const int c = v.toInt();
    return (c >= 0 && c <= static_cast<int>(PlaneCategory::SuperHeavy)) ? static_cast<PlaneCategory>(c)
                                                                        : PlaneCategory::None;
}

AircraftEntry readAircraft(const QSqlQuery &r)
{
    return {.hex = s(r.value(0)),
            .call = s(r.value(1)),
            .reg = s(r.value(2)),
            .type_code = s(r.value(3)),
            .last_updated = fromUnix(r.value(4))};
}

AircraftType readType(const QSqlQuery &r)
{
    return {.icao = s(r.value(0)),
            .iata = s(r.value(1)),
            .manufacturer = s(r.value(2)),
            .model = s(r.value(3)),
            .category = category(r.value(4)),
            .last_updated = fromUnix(r.value(5))};
}

Airline readAirline(const QSqlQuery &r)
{
    return {.icao = s(r.value(0)),
            .iata = s(r.value(1)),
            .name = s(r.value(2)),
            .country = s(r.value(3)),
            .last_updated = fromUnix(r.value(4))};
}

Airport readAirport(const QSqlQuery &r)
{
    return {.icao = s(r.value(0)),
            .iata = s(r.value(1)),
            .position = {.lat_deg = r.value(2).toDouble(), .lon_deg = r.value(3).toDouble()},
            .alt_m = r.value(4).toDouble(),
            .name = s(r.value(5)),
            .country = s(r.value(6)),
            .last_updated = fromUnix(r.value(7))};
}

RegistrationPrefix readPrefix(const QSqlQuery &r)
{
    return {.prefix = s(r.value(0)),
            .country = s(r.value(1)),
            .remarks = s(r.value(2)),
            .last_updated = fromUnix(r.value(3))};
}

/// The most recent row of \p table whose \p column equals \p key (already
/// normalised). An empty key never matches: empty codes are "unknown".
template <typename T, typename Read>
Result<std::optional<T>> findOne(const QSqlDatabase &db, QLatin1StringView cols, const QString &table,
                                 const QString &column, const std::string &key, Read read)
{
    if (key.empty())
        return std::optional<T>{};
    QSqlQuery r(db);
    r.prepare(
        QStringLiteral("SELECT %1 FROM %2 WHERE %3 = :key ORDER BY LastUpdated DESC, rowid DESC LIMIT 1")
            .arg(cols, table, column));
    r.bindValue(QStringLiteral(":key"), q(key));
    if (!r.exec())
        return sqlFail(r);
    if (!r.next())
        return std::optional<T>{};
    return std::optional<T>(read(r));
}

Result<long long> count(const QSqlDatabase &db, const QString &table)
{
    QSqlQuery r(db);
    if (!r.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(table)) || !r.next())
        return sqlFail(r);
    return r.value(0).toLongLong();
}

Result<void> exec(QSqlQuery &r)
{
    if (!r.exec())
        return sqlFail(r);
    return {};
}

} // namespace

std::string airlineDesignator(std::string_view call)
{
    const std::string c = upperTrimmed(call);
    if (c.size() < 3 ||
        !std::all_of(c.begin(), c.begin() + 3, [](char ch) { return ch >= 'A' && ch <= 'Z'; }))
        return {};
    return c.substr(0, 3);
}

// port of AircraftDatabase.AircraftRegistrationFindByReg (the candidate loop)
std::vector<std::string> registrationPrefixCandidates(std::string_view reg_in)
{
    std::string reg = upperTrimmed(reg_in);
    if (reg.empty())
        return {};
    // US registration: insert '-' after the 'N'. Upstream read reg[1] even for
    // "N" alone (D30).
    if (reg.front() == 'N') {
        if (reg.size() < 2 || std::isdigit(static_cast<unsigned char>(reg[1])) == 0)
            return {};
        reg.insert(1, 1, '-');
    }
    const std::size_t dash = reg.find('-');
    // Upstream let a registration without '-' through and threw on
    // Substring(0, -1) (D30).
    if (dash == std::string::npos || dash == 0)
        return {};
    // upstream: stop = dash - 1; lengths i = stop + 2 down to stop, i.e. the
    // prefix with its '-', without it, and one character shorter. The empty
    // prefix upstream also tried ("D-AIAB" → "") is skipped.
    std::vector<std::string> out;
    for (std::size_t len = dash + 1; len + 1 >= dash && len > 0; --len)
        out.push_back(reg.substr(0, len));
    return out;
}

QString AircraftDatabase::defaultFile(const QString &data_dir)
{
    return QDir(data_dir).filePath(QStringLiteral("aircraft.db3"));
}

QString AircraftDatabase::defaultAirlinesFile(const QString &data_dir)
{
    return QDir(data_dir).filePath(QStringLiteral("airlines.db3"));
}

Result<AircraftDatabase> AircraftDatabase::open(const QString &file, const QString &airlines_file)
{
    auto db = Database::open(file, migrations());
    if (!db)
        return std::unexpected(db.error());

    bool attached = false;
    if (!airlines_file.isEmpty() && QFileInfo(airlines_file).isFile()) {
        QSqlQuery a(db->handle());
        a.prepare(QStringLiteral("ATTACH DATABASE :file AS ol"));
        a.bindValue(QStringLiteral(":file"), airlines_file);
        if (!a.exec()) {
            qCWarning(jetsked_aircraft).noquote()
                << QStringLiteral("cannot attach %1: %2").arg(airlines_file, a.lastError().text());
        } else {
            QSqlQuery t(db->handle());
            attached = t.exec(QStringLiteral(
                           "SELECT 1 FROM ol.sqlite_master WHERE type = 'table' AND name = 'Airlines'")) &&
                       t.next();
            if (!attached) {
                qCWarning(jetsked_aircraft).noquote()
                    << QStringLiteral("%1 has no Airlines table; ignored").arg(airlines_file);
                QSqlQuery d(db->handle());
                (void)d.exec(QStringLiteral("DETACH DATABASE ol"));
            }
        }
    }
    return AircraftDatabase(std::move(*db), attached);
}

Result<std::optional<AircraftEntry>> AircraftDatabase::aircraftByHex(std::string_view hex) const
{
    return findOne<AircraftEntry>(m_db.handle(), kAircraftCols, QStringLiteral("Aircrafts"),
                                  QStringLiteral("Hex"), hexKey(hex), readAircraft);
}

Result<std::optional<AircraftEntry>> AircraftDatabase::aircraftByReg(std::string_view reg) const
{
    return findOne<AircraftEntry>(m_db.handle(), kAircraftCols, QStringLiteral("Aircrafts"),
                                  QStringLiteral("Reg"), upperTrimmed(reg), readAircraft);
}

Result<std::optional<AircraftEntry>> AircraftDatabase::aircraftByCall(std::string_view call) const
{
    return findOne<AircraftEntry>(m_db.handle(), kAircraftCols, QStringLiteral("Aircrafts"),
                                  QStringLiteral("Call"), upperTrimmed(call), readAircraft);
}

Result<std::optional<AircraftType>> AircraftDatabase::typeByIcao(std::string_view icao) const
{
    return findOne<AircraftType>(m_db.handle(), kTypeCols, QStringLiteral("AircraftTypes"),
                                 QStringLiteral("ICAO"), upperTrimmed(icao), readType);
}

Result<std::optional<AircraftType>> AircraftDatabase::typeByIata(std::string_view iata) const
{
    return findOne<AircraftType>(m_db.handle(), kTypeCols, QStringLiteral("AircraftTypes"),
                                 QStringLiteral("IATA"), upperTrimmed(iata), readType);
}

Result<std::optional<Airline>> AircraftDatabase::airlineByIcao(std::string_view icao) const
{
    const std::string key = upperTrimmed(icao);
    auto own = findOne<Airline>(m_db.handle(), kAirlineCols, QStringLiteral("main.Airlines"),
                                QStringLiteral("ICAO"), key, readAirline);
    if (!own || *own || !m_airlines)
        return own;
    return findOne<Airline>(m_db.handle(), kAirlineCols, QStringLiteral("ol.Airlines"),
                            QStringLiteral("ICAO"), key, readAirline);
}

Result<std::optional<Airline>> AircraftDatabase::airlineByIata(std::string_view iata) const
{
    const std::string key = upperTrimmed(iata);
    auto own = findOne<Airline>(m_db.handle(), kAirlineCols, QStringLiteral("main.Airlines"),
                                QStringLiteral("IATA"), key, readAirline);
    if (!own || *own || !m_airlines)
        return own;
    return findOne<Airline>(m_db.handle(), kAirlineCols, QStringLiteral("ol.Airlines"),
                            QStringLiteral("IATA"), key, readAirline);
}

Result<std::optional<Airline>> AircraftDatabase::airlineForCallsign(std::string_view call) const
{
    return airlineByIcao(airlineDesignator(call));
}

Result<std::optional<Airport>> AircraftDatabase::airportByIcao(std::string_view icao) const
{
    return findOne<Airport>(m_db.handle(), kAirportCols, QStringLiteral("Airports"), QStringLiteral("ICAO"),
                            upperTrimmed(icao), readAirport);
}

Result<std::optional<Airport>> AircraftDatabase::airportByIata(std::string_view iata) const
{
    return findOne<Airport>(m_db.handle(), kAirportCols, QStringLiteral("Airports"), QStringLiteral("IATA"),
                            upperTrimmed(iata), readAirport);
}

Result<std::optional<RegistrationPrefix>> AircraftDatabase::registrationPrefix(std::string_view reg) const
{
    for (const std::string &candidate : registrationPrefixCandidates(reg)) {
        auto found =
            findOne<RegistrationPrefix>(m_db.handle(), kPrefixCols, QStringLiteral("AircraftRegistrations"),
                                        QStringLiteral("Prefix"), candidate, readPrefix);
        if (!found || *found)
            return found;
    }
    return std::optional<RegistrationPrefix>{};
}

Result<void> AircraftDatabase::enrich(PlaneInfo &plane) const
{
    if (plane.reg.empty() || plane.type.empty() || plane.call.empty()) {
        auto ac = aircraftByHex(plane.hex);
        if (!ac)
            return std::unexpected(ac.error());
        if (*ac) {
            if (plane.reg.empty())
                plane.reg = (*ac)->reg;
            if (plane.type.empty())
                plane.type = (*ac)->type_code;
            if (plane.call.empty())
                plane.call = (*ac)->call;
        }
    }
    if (!plane.type.empty() &&
        (plane.manufacturer.empty() || plane.model.empty() || plane.category == PlaneCategory::None)) {
        auto type = typeByIcao(plane.type);
        if (!type)
            return std::unexpected(type.error());
        if (*type) {
            if (plane.manufacturer.empty())
                plane.manufacturer = (*type)->manufacturer;
            if (plane.model.empty())
                plane.model = (*type)->model;
            if (plane.category == PlaneCategory::None)
                plane.category = (*type)->category;
        }
    }
    return {};
}

Result<void> AircraftDatabase::putAircraft(const AircraftEntry &a)
{
    const std::string hex = hexKey(a.hex);
    if (hex.empty())
        return fail(tr("invalid ICAO hex address '%1'").arg(q(a.hex)));
    QSqlQuery r(m_db.handle());
    r.prepare(QStringLiteral("INSERT OR REPLACE INTO Aircrafts (%1) VALUES (:hex, :call, :reg, :type, :t)")
                  .arg(kAircraftCols));
    r.bindValue(QStringLiteral(":hex"), q(hex));
    r.bindValue(QStringLiteral(":call"), q(upperTrimmed(a.call)));
    r.bindValue(QStringLiteral(":reg"), q(upperTrimmed(a.reg)));
    r.bindValue(QStringLiteral(":type"), q(upperTrimmed(a.type_code)));
    r.bindValue(QStringLiteral(":t"), toUnix(a.last_updated));
    return exec(r);
}

Result<void> AircraftDatabase::putType(const AircraftType &t)
{
    QSqlQuery r(m_db.handle());
    r.prepare(QStringLiteral("INSERT OR REPLACE INTO AircraftTypes (%1) VALUES (:icao, :iata, :man, :model, "
                             ":cat, :t)")
                  .arg(kTypeCols));
    r.bindValue(QStringLiteral(":icao"), q(upperTrimmed(t.icao)));
    r.bindValue(QStringLiteral(":iata"), q(upperTrimmed(t.iata)));
    r.bindValue(QStringLiteral(":man"), q(t.manufacturer));
    r.bindValue(QStringLiteral(":model"), q(t.model));
    r.bindValue(QStringLiteral(":cat"), static_cast<int>(t.category));
    r.bindValue(QStringLiteral(":t"), toUnix(t.last_updated));
    return exec(r);
}

Result<void> AircraftDatabase::putAirline(const Airline &a)
{
    QSqlQuery r(m_db.handle());
    r.prepare(
        QStringLiteral("INSERT OR REPLACE INTO main.Airlines (%1) VALUES (:icao, :iata, :name, :country, :t)")
            .arg(kAirlineCols));
    r.bindValue(QStringLiteral(":icao"), q(upperTrimmed(a.icao)));
    r.bindValue(QStringLiteral(":iata"), q(upperTrimmed(a.iata)));
    r.bindValue(QStringLiteral(":name"), q(a.name));
    r.bindValue(QStringLiteral(":country"), q(a.country));
    r.bindValue(QStringLiteral(":t"), toUnix(a.last_updated));
    return exec(r);
}

Result<void> AircraftDatabase::putAirport(const Airport &a)
{
    if (!geo::isValid(a.position))
        return fail(tr("invalid airport position"));
    QSqlQuery r(m_db.handle());
    r.prepare(QStringLiteral("INSERT OR REPLACE INTO Airports (%1) VALUES (:icao, :iata, :lat, :lon, :alt, "
                             ":name, :country, :t)")
                  .arg(kAirportCols));
    r.bindValue(QStringLiteral(":icao"), q(upperTrimmed(a.icao)));
    r.bindValue(QStringLiteral(":iata"), q(upperTrimmed(a.iata)));
    r.bindValue(QStringLiteral(":lat"), a.position.lat_deg);
    r.bindValue(QStringLiteral(":lon"), a.position.lon_deg);
    r.bindValue(QStringLiteral(":alt"), a.alt_m);
    r.bindValue(QStringLiteral(":name"), q(a.name));
    r.bindValue(QStringLiteral(":country"), q(a.country));
    r.bindValue(QStringLiteral(":t"), toUnix(a.last_updated));
    return exec(r);
}

Result<void> AircraftDatabase::putRegistrationPrefix(const RegistrationPrefix &p)
{
    QSqlQuery r(m_db.handle());
    r.prepare(QStringLiteral("INSERT OR REPLACE INTO AircraftRegistrations (%1) VALUES (:prefix, :country, "
                             ":remarks, :t)")
                  .arg(kPrefixCols));
    r.bindValue(QStringLiteral(":prefix"), q(upperTrimmed(p.prefix)));
    r.bindValue(QStringLiteral(":country"), q(p.country));
    r.bindValue(QStringLiteral(":remarks"), q(p.remarks));
    r.bindValue(QStringLiteral(":t"), toUnix(p.last_updated));
    return exec(r);
}

// port of AircraftDatabase.AircraftBulkInsertOrUpdateIfNewer, as one UPSERT
Result<std::size_t> AircraftDatabase::mergeAircraft(std::span<const AircraftEntry> rows)
{
    QSqlDatabase db = m_db.handle();
    if (!db.transaction())
        return fail(tr("aircraft database: %1").arg(db.lastError().text()));
    QSqlQuery r(db);
    r.prepare(QStringLiteral(
        "INSERT INTO Aircrafts (Hex, Call, Reg, TypeCode, LastUpdated) VALUES (:hex, :call, :reg, :type, :t) "
        "ON CONFLICT (Hex) DO UPDATE SET "
        "Call = CASE WHEN excluded.Call <> '' THEN excluded.Call ELSE Aircrafts.Call END, "
        "Reg = CASE WHEN excluded.Reg <> '' THEN excluded.Reg ELSE Aircrafts.Reg END, "
        "TypeCode = CASE WHEN excluded.TypeCode <> '' THEN excluded.TypeCode ELSE Aircrafts.TypeCode END, "
        "LastUpdated = excluded.LastUpdated "
        "WHERE excluded.LastUpdated >= IFNULL(Aircrafts.LastUpdated, 0)"));
    std::size_t changed = 0;
    for (const AircraftEntry &a : rows) {
        const std::string hex = hexKey(a.hex);
        if (hex.empty())
            continue;
        r.bindValue(QStringLiteral(":hex"), q(hex));
        r.bindValue(QStringLiteral(":call"), q(upperTrimmed(a.call)));
        r.bindValue(QStringLiteral(":reg"), q(upperTrimmed(a.reg)));
        r.bindValue(QStringLiteral(":type"), q(upperTrimmed(a.type_code)));
        r.bindValue(QStringLiteral(":t"), toUnix(a.last_updated));
        if (!r.exec()) {
            auto err = sqlFail(r);
            db.rollback();
            return err;
        }
        changed += r.numRowsAffected() > 0 ? 1U : 0U;
    }
    if (!db.commit())
        return fail(tr("aircraft database: %1").arg(db.lastError().text()));
    return changed;
}

Result<long long> AircraftDatabase::aircraftCount() const
{
    return count(m_db.handle(), QStringLiteral("Aircrafts"));
}

Result<long long> AircraftDatabase::typeCount() const
{
    return count(m_db.handle(), QStringLiteral("AircraftTypes"));
}

Result<long long> AircraftDatabase::airlineCount() const
{
    auto own = count(m_db.handle(), QStringLiteral("main.Airlines"));
    if (!own || !m_airlines)
        return own;
    auto other = count(m_db.handle(), QStringLiteral("ol.Airlines"));
    if (!other)
        return other;
    return *own + *other;
}

Result<long long> AircraftDatabase::airportCount() const
{
    return count(m_db.handle(), QStringLiteral("Airports"));
}

} // namespace jetsked::aircraft
