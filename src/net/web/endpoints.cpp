// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
//
// Port of the Deliver* functions of AirScout/Webserver.cs. The JSON shapes
// are those of Newtonsoft.Json serialising upstream's classes
// (LocationDesignator, QRVDesignator, ElevationPathDesignator,
// PropagationPathDesignator, PlaneInfo, AirportDesignator, Band,
// PlaneCategory): enums are numbers, DateTime is ISO 8601 UTC and NaN or
// infinity is a string (FloatFormatHandling.String).

#include "endpoints.h"

#include "jetsked/core/band_settings.h"
#include "jetsked/core/callsign.h"
#include "jetsked/core/maidenhead.h"
#include "jetsked/core/plane.h"
#include "jetsked/elevation/model.h"
#include "jetsked/net/logging.h"
#include "jetsked/version.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QUrlQuery>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <string_view>
#include <utility>
#include <variant>

namespace jetsked::net::web {

namespace st = jetsked::stations;
using std::chrono::system_clock;

namespace {

constexpr double kMetersPerFoot = 0.3048;
constexpr double kMetersPerNauticalMile = 1852.0;
/// Upstream's value of an empty double (double.MaxValue / MinValue).
constexpr double kDoubleMax = std::numeric_limits<double>::max();

QString qs(std::string_view s)
{
    return QString::fromUtf8(s.data(), static_cast<qsizetype>(s.size()));
}

std::string ss(const QString &s)
{
    return s.toStdString();
}

/// A double as Newtonsoft.Json writes it with FloatFormatHandling.String.
QJsonValue num(double v)
{
    if (std::isnan(v))
        return QStringLiteral("NaN");
    if (std::isinf(v))
        return v > 0 ? QStringLiteral("Infinity") : QStringLiteral("-Infinity");
    return v;
}

/// System.Int16 as upstream stored elevations.
int toShort(double v)
{
    if (!std::isfinite(v))
        return 0;
    const double r = std::round(v);
    return static_cast<int>(std::clamp(r, -32768.0, 32767.0));
}

Reply json(const QJsonDocument &doc)
{
    return {.status = 200, .mime = kJsonMime.toByteArray(), .body = doc.toJson(QJsonDocument::Indented)};
}

/// Upstream's error answer: plain text, status 200.
Reply text(const QString &message)
{
    return {.status = 200, .mime = kJsonMime.toByteArray(), .body = message.toUtf8()};
}

system_clock::time_point now()
{
    return system_clock::now();
}

st::Timestamp nowSeconds()
{
    return std::chrono::time_point_cast<std::chrono::seconds>(now());
}

/// DateTime.MinValue, the default of every unset DateTime upstream.
QString minTime()
{
    return QStringLiteral("0001-01-01T00:00:00Z");
}

QJsonObject locationJson(const st::Location &l, double elevation_m, bool best_case)
{
    // LocationDesignator: Call, Loc, Lat, Lon, Source, Hits, Elevation,
    // BestCaseElevation (public fields) and LastUpdated (SQLiteEntry)
    return QJsonObject{
        {QStringLiteral("Call"), qs(l.call)},
        {QStringLiteral("Loc"), qs(l.loc)},
        {QStringLiteral("Lat"), num(l.position.lat_deg)},
        {QStringLiteral("Lon"), num(l.position.lon_deg)},
        {QStringLiteral("Source"), static_cast<int>(l.source)},
        {QStringLiteral("Hits"), l.hits},
        {QStringLiteral("Elevation"), toShort(elevation_m)},
        {QStringLiteral("BestCaseElevation"), best_case},
        {QStringLiteral("LastUpdated"), isoTime(l.last_updated)},
    };
}

QJsonObject siteJson(const st::StationSite &s)
{
    return locationJson(s.location, s.elevation_m, s.best_case);
}

QJsonObject qrvJson(const st::Qrv &q)
{
    return QJsonObject{
        {QStringLiteral("Call"), qs(q.call)},
        {QStringLiteral("Loc"), qs(q.loc)},
        {QStringLiteral("Band"), static_cast<int>(q.band)},
        {QStringLiteral("AntennaHeight"), num(q.antenna_height_m)},
        {QStringLiteral("AntennaGain"), num(q.antenna_gain_dbi)},
        {QStringLiteral("Power"), num(q.power_w)},
        {QStringLiteral("LastUpdated"), isoTime(q.last_updated)},
    };
}

QJsonObject planeJson(const aircraft::NearestPlane &n)
{
    // PlaneInfo: properties and public fields in declaration order
    const PlaneInfo &p = n.plane;
    const double alt_ft = p.alt_m / kMetersPerFoot;
    const double speed_kt = p.speed_mps * 3600.0 / kMetersPerNauticalMile;
    const int vspeed_fpm =
        p.vspeed_mps ? static_cast<int>(std::lround(*p.vspeed_mps / kMetersPerFoot * 60.0)) : 0;
    QJsonValue intpoint;
    if (n.crossing)
        intpoint = QJsonObject{{QStringLiteral("Lat"), num(n.crossing->lat_deg)},
                               {QStringLiteral("Lon"), num(n.crossing->lon_deg)}};
    return QJsonObject{
        {QStringLiteral("Time"), isoTime(p.time)},
        {QStringLiteral("Call"), qs(p.call)},
        {QStringLiteral("Reg"), qs(p.reg)},
        {QStringLiteral("Hex"), qs(p.hex)},
        {QStringLiteral("Lat"), num(p.position.lat_deg)},
        {QStringLiteral("Lon"), num(p.position.lon_deg)},
        {QStringLiteral("Alt"), num(alt_ft)},
        {QStringLiteral("Alt_m"), num(p.alt_m)},
        {QStringLiteral("Track"), num(p.track_deg)},
        {QStringLiteral("Speed"), num(speed_kt)},
        {QStringLiteral("Speed_kmh"), num(p.speed_mps * 3.6)},
        {QStringLiteral("Type"), qs(p.type)},
        {QStringLiteral("Manufacturer"), qs(p.manufacturer)},
        {QStringLiteral("Model"), qs(p.model)},
        {QStringLiteral("Category"), static_cast<int>(p.category)},
        {QStringLiteral("From"), qs(p.from)},
        {QStringLiteral("To"), qs(p.to)},
        {QStringLiteral("VSpeed"), vspeed_fpm},
        {QStringLiteral("IntPoint"), intpoint},
        {QStringLiteral("IntQRB"), num(n.crossing ? n.qrb_km : kDoubleMax)},
        {QStringLiteral("AltDiff"), num(n.alt_diff_m)},
        {QStringLiteral("Potential"), n.potential},
        {QStringLiteral("Eps1"), num(n.eps1_rad)},
        {QStringLiteral("Eps2"), num(n.eps2_rad)},
        {QStringLiteral("Theta1"), num(n.theta1_rad)},
        {QStringLiteral("Theta2"), num(n.theta2_rad)},
        {QStringLiteral("Angle"), num(n.angle_rad)},
        {QStringLiteral("Squint"), num(n.squint_rad)},
        // not tracked by JetSked: upstream's defaults
        {QStringLiteral("SignalStrength"), num(-kDoubleMax)},
        {QStringLiteral("Ambiguous"), false},
        {QStringLiteral("Comment"), QString()},
        {QStringLiteral("OldTime"), minTime()},
        {QStringLiteral("OldLat"), 0.0},
        {QStringLiteral("OldLon"), 0.0},
        {QStringLiteral("OldAlt"), 0.0},
        {QStringLiteral("OldTrack"), 0.0},
        {QStringLiteral("OldSpeed"), 0.0},
    };
}

QString notValid(const QString &value, const char *what)
{
    return QStringLiteral("Error: %1 is not a valid %2!").arg(value, QString::fromLatin1(what));
}

/// A number parameter: nullopt if absent, an error text if malformed or out of range.
struct NumberParam {
    std::optional<double> value;
    QString error;
};

NumberParam numberParam(const QString &text, double limit, const char *what)
{
    if (text.isEmpty())
        return {};
    bool ok = false;
    const double v = text.trimmed().toDouble(&ok); // always the C locale
    // D40: non-finite or out-of-range values are rejected rather than passed on
    if (!ok || !std::isfinite(v) || std::abs(v) > limit)
        return {.value = std::nullopt, .error = notValid(text, what)};
    return {.value = v, .error = {}};
}

std::optional<std::string> locatorOf(const geo::GeoPoint &p)
{
    // MaidenheadLocator.LocFromLatLon(lat, lon, false, 3)
    return maidenhead::fromLatLon(p, false, 3);
}

int versionMajor()
{
    const std::string_view v = kVersion;
    int major = 0;
    for (const char c : v) {
        if (c < '0' || c > '9')
            break;
        major = major * 10 + (c - '0');
    }
    return major;
}

QString jsonString(const QString &s)
{
    // a JSON string literal: serialise a one-element array and strip the brackets
    const QByteArray a = QJsonDocument(QJsonArray{s}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(a.mid(1, a.size() - 2));
}

std::vector<aircraft::Airport> readAirports(const QString &file)
{
    std::vector<aircraft::Airport> out;
    if (file.isEmpty() || !QFileInfo::exists(file))
        return out;
    static std::atomic<int> counter{0};
    const QString name = QStringLiteral("jetsked_web_airports_%1").arg(counter.fetch_add(1));
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(file);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (db.open()) {
            QSqlQuery q(db);
            if (q.exec(QStringLiteral("SELECT ICAO, IATA, Lat, Lon, Alt, Airport, Country, LastUpdated FROM "
                                      "Airports ORDER BY ICAO, IATA"))) {
                while (q.next()) {
                    aircraft::Airport a;
                    a.icao = q.value(0).toString().toStdString();
                    a.iata = q.value(1).toString().toStdString();
                    a.position = {.lat_deg = q.value(2).toDouble(), .lon_deg = q.value(3).toDouble()};
                    a.alt_m = q.value(4).toDouble();
                    a.name = q.value(5).toString().toStdString();
                    a.country = q.value(6).toString().toStdString();
                    a.last_updated = st::Timestamp{std::chrono::seconds{q.value(7).toLongLong()}};
                    out.push_back(std::move(a));
                }
            } else {
                qCWarning(jetsked_net).noquote() << "cannot read airports:" << q.lastError().text();
            }
        } else {
            qCWarning(jetsked_net).noquote() << "cannot open" << file;
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
    return out;
}

} // namespace

// --- helpers shared with the server and the tests --------------------------

Query parseQuery(const QUrl &url)
{
    Query out;
    const QString query = url.query(QUrl::FullyEncoded);
    for (const QString &part : query.split(u'&', Qt::SkipEmptyParts)) {
        const qsizetype eq = part.indexOf(u'=');
        QString key = eq < 0 ? part : part.left(eq);
        QString value = eq < 0 ? QString() : part.mid(eq + 1);
        const auto decode = [](QString s) {
            s.replace(u'+', u' ');
            return QUrl::fromPercentEncoding(s.toUtf8()).toUpper();
        };
        key = decode(key);
        value = decode(value);
        if (const auto it = out.find(key); it != out.end())
            *it = QStringLiteral("%1,%2").arg(*it, value);
        else
            out.insert(key, value);
    }
    return out;
}

bool isSecretKey(const QString &key)
{
    QString k = key.toLower();
    k.remove(u'_');
    k.remove(u'-');
    k.remove(u' ');
    static const QStringList kContains{QStringLiteral("password"),   QStringLiteral("passwd"),
                                       QStringLiteral("secret"),     QStringLiteral("apikey"),
                                       QStringLiteral("token"),      QStringLiteral("credential"),
                                       QStringLiteral("instanceid"), QStringLiteral("deviceid")};
    static const QStringList kEquals{QStringLiteral("key"),      QStringLiteral("user"),
                                     QStringLiteral("username"), QStringLiteral("login"),
                                     QStringLiteral("clientid"), QStringLiteral("auth")};
    for (const QString &s : kContains) {
        if (k.contains(s))
            return true;
    }
    return kEquals.contains(k);
}

namespace {

QJsonValue blank(const QJsonValue &v)
{
    switch (v.type()) {
    case QJsonValue::String: return QString();
    case QJsonValue::Double: return 0;
    case QJsonValue::Bool: return false;
    case QJsonValue::Array: return QJsonArray();
    case QJsonValue::Object: return QJsonObject();
    default: return v; // null, undefined
    }
}

QString scrubUrl(const QString &s)
{
    if (!s.contains(u"://"))
        return s;
    QUrl url(s, QUrl::StrictMode);
    if (!url.isValid())
        return s;
    bool changed = false;
    if (!url.userInfo().isEmpty()) {
        url.setUserInfo(QString());
        changed = true;
    }
    if (url.hasQuery()) {
        QUrlQuery q(url);
        auto items = q.queryItems(QUrl::FullyEncoded);
        for (auto &[k, v] : items) {
            // keep placeholders such as {apikey}, blank real values
            if (isSecretKey(k) && !v.isEmpty() && !(v.startsWith(u'{') && v.endsWith(u'}'))) {
                v.clear();
                changed = true;
            }
        }
        if (changed) {
            q.setQueryItems(items);
            url.setQuery(q);
        }
    }
    return changed ? url.toString(QUrl::FullyEncoded) : s;
}

} // namespace

QJsonValue scrubSecrets(const QJsonValue &value)
{
    if (value.isObject()) {
        QJsonObject o = value.toObject();
        for (auto it = o.begin(); it != o.end(); ++it)
            *it = isSecretKey(it.key()) ? blank(*it) : scrubSecrets(*it);
        return o;
    }
    if (value.isArray()) {
        QJsonArray a = value.toArray();
        for (QJsonValueRef v : a)
            v = scrubSecrets(v);
        return a;
    }
    if (value.isString())
        return scrubUrl(value.toString());
    return value;
}

QString isoTime(system_clock::time_point t)
{
    using namespace std::chrono;
    const auto day = floor<days>(t);
    const year_month_day ymd{day};
    const hh_mm_ss hms{duration_cast<nanoseconds>(t - day)};
    QString s = QStringLiteral("%1-%2-%3T%4:%5:%6")
                    .arg(static_cast<int>(ymd.year()), 4, 10, QLatin1Char('0'))
                    .arg(static_cast<unsigned>(ymd.month()), 2, 10, QLatin1Char('0'))
                    .arg(static_cast<unsigned>(ymd.day()), 2, 10, QLatin1Char('0'))
                    .arg(hms.hours().count(), 2, 10, QLatin1Char('0'))
                    .arg(hms.minutes().count(), 2, 10, QLatin1Char('0'))
                    .arg(static_cast<long long>(hms.seconds().count()), 2, 10, QLatin1Char('0'));
    const long long ticks = hms.subseconds().count() / 100; // .NET ticks: 100 ns
    if (ticks > 0) {
        QString frac = QStringLiteral("%1").arg(ticks, 7, 10, QLatin1Char('0'));
        while (frac.endsWith(u'0'))
            frac.chop(1);
        s += u'.';
        s += frac;
    }
    s += u'Z';
    return s;
}

// --- Endpoints -------------------------------------------------------------

Endpoints::Endpoints(const WebServer::Config &config) : m_config(config), m_service(config.service)
{
    if (config.service.source)
        m_elevation = elevation::elevationFn(*config.service.source);
    else
        m_elevation = [](const geo::GeoPoint &) { return elevation::ElevationSource::Sample{}; };
}

Endpoints::~Endpoints() = default;

QString Endpoints::dataDir() const
{
    return m_config.service.data_dir;
}

const st::StationDatabase *Endpoints::stationDb()
{
    if (!m_stations_opened) {
        m_stations_opened = true;
        const QString dir = dataDir();
        if (!dir.isEmpty()) {
            if (auto db = st::StationDatabase::open(st::StationDatabase::defaultFile(dir)))
                m_stations = std::move(*db);
            else
                qCWarning(jetsked_net).noquote() << "station database unavailable:" << db.error().message;
        }
    }
    return m_stations ? &*m_stations : nullptr;
}

double Endpoints::stepWidthM() const
{
    return elevation::model::defaultStepWidthM(m_config.service.model);
}

std::optional<st::StationSite> Endpoints::locationFind(const std::string &call, const std::string &loc,
                                                       bool best_case)
{
    std::optional<st::Location> l;
    if (const st::StationDatabase *db = stationDb()) {
        auto found = loc.empty() ? db->find(call) : db->find(call, loc);
        if (found && *found)
            l = std::move(**found);
        else if (!found)
            qCWarning(jetsked_net).noquote() << "station lookup failed:" << found.error().message;
    }
    // loc set: from the database, or the centre of the locator
    if (!l && !loc.empty())
        l = st::locationFromLoc(call, loc, nowSeconds());
    if (!l)
        return std::nullopt;
    return st::resolveSite(*l, m_elevation, best_case, stepWidthM());
}

st::Qrv Endpoints::qrvFor(const std::string &call, const std::string &loc, Band band)
{
    const st::Qrv def = st::defaultQrv(call, loc, band);
    st::Qrv qrv = def;
    if (const st::StationDatabase *db = stationDb()) {
        if (auto q = db->qrvOrDefault(call, loc, band))
            qrv = *q;
    }
    if (qrv.antenna_height_m == 0)
        qrv.antenna_height_m = def.antenna_height_m;
    if (qrv.antenna_gain_dbi == 0)
        qrv.antenna_gain_dbi = def.antenna_gain_dbi;
    if (qrv.power_w == 0)
        qrv.power_w = def.power_w;
    return qrv;
}

std::optional<Reply> Endpoints::handle(const QString &path, const Query &query)
{
    const QString p = path.toLower();
    if (p == u"/planes.json")
        return planes();
    if (p == u"/aircraftlist.json")
        return aircraftList();
    if (p == u"/version.json")
        return version();
    if (p == u"/settings.json")
        return settings();
    if (p == u"/bands.json")
        return bands();
    if (p == u"/bandvalues.json")
        return bandValues();
    if (p == u"/aircraftcategories.json")
        return aircraftCategories();
    if (p == u"/location.json")
        return location(query);
    if (p == u"/qrv.json")
        return qrv(query);
    if (p == u"/elevationpath.json")
        return elevationPath(query);
    if (p == u"/propagationpath.json")
        return propagationPath(query);
    if (p == u"/nearestplanes.json")
        return nearestPlanes(query);
    if (p == u"/airports.json")
        return airports();
    if (p == u"/planefeedsettings.json")
        return planeFeedSettings();
    return std::nullopt;
}

Reply Endpoints::planes()
{
    // Port of MapDlg.cs:bw_JSONWriter_DoWork (written to planes.json once a
    // minute upstream, built on request here; D41).
    const auto list =
        m_config.service.planes ? m_config.service.planes->getAll(now()) : std::vector<PlaneInfo>{};
    QString out = QStringLiteral("{\"full_count\":%1,\"version\":%2").arg(list.size()).arg(versionMajor());
    int i = 0;
    for (const PlaneInfo &p : list) {
        const auto secs = std::chrono::duration_cast<std::chrono::seconds>(p.time.time_since_epoch()).count();
        const QString fields =
            QStringList{
                jsonString(qs(p.hex)),
                QString::number(p.position.lat_deg, 'f', 4),
                QString::number(p.position.lon_deg, 'f', 4),
                QString::number(p.track_deg, 'f', 0),
                QString::number(p.alt_m / kMetersPerFoot, 'f', 0),
                QString::number(p.speed_mps * 3600.0 / kMetersPerNauticalMile, 'f', 0),
                QStringLiteral("\"\""), // squawk
                QStringLiteral("\"\""), // radar
                jsonString(qs(p.type)),
                jsonString(qs(p.reg)),
                QString::number(secs),
                QStringLiteral("\"\""), // departure (upstream always empty)
                QStringLiteral("\"\""), // destination
                QStringLiteral("\"\""), // flight
                QStringLiteral("0"),
                QStringLiteral("0"),
                jsonString(qs(p.call)),
                QStringLiteral("0"),
            }
                .join(u',');
        out += QStringLiteral(",\"%1\":[%2]\n").arg(i, 8, 16, QLatin1Char('0')).arg(fields);
        ++i;
    }
    out += QStringLiteral("}\n");
    return {.status = 200, .mime = kJsonMime.toByteArray(), .body = out.toUtf8()};
}

Reply Endpoints::aircraftList()
{
    // Upstream relayed the raw response of its VRS feed (vrsplanes.json);
    // JetSked builds the same Virtual Radar Server shape from the plane
    // cache (D41).
    const auto t = now();
    const auto list = m_config.service.planes ? m_config.service.planes->getAll(t) : std::vector<PlaneInfo>{};
    const auto ms = [](system_clock::time_point tp) {
        return static_cast<double>(
            std::chrono::duration_cast<std::chrono::milliseconds>(tp.time_since_epoch()).count());
    };
    QJsonArray ac;
    for (const PlaneInfo &p : list) {
        bool ok = false;
        const int id = qs(p.hex).toInt(&ok, 16);
        QJsonObject o{
            {QStringLiteral("Id"), ok ? id : 0},
            {QStringLiteral("Icao"), qs(p.hex)},
            {QStringLiteral("Reg"), qs(p.reg)},
            {QStringLiteral("Call"), qs(p.call)},
            {QStringLiteral("Lat"), num(p.position.lat_deg)},
            {QStringLiteral("Long"), num(p.position.lon_deg)},
            {QStringLiteral("PosTime"), ms(p.time)},
            {QStringLiteral("Alt"), static_cast<int>(std::lround(p.alt_m / kMetersPerFoot))},
            {QStringLiteral("GAlt"), static_cast<int>(std::lround(p.alt_m / kMetersPerFoot))},
            {QStringLiteral("Spd"), num(p.speed_mps * 3600.0 / kMetersPerNauticalMile)},
            {QStringLiteral("Trak"), num(p.track_deg)},
            {QStringLiteral("Type"), qs(p.type)},
            {QStringLiteral("Mdl"), qs(p.model)},
            {QStringLiteral("Man"), qs(p.manufacturer)},
            {QStringLiteral("From"), qs(p.from)},
            {QStringLiteral("To"), qs(p.to)},
            // VRS wake turbulence category: 0 none, 1 light, 2 medium, 3 heavy
            {QStringLiteral("WTC"), std::min(static_cast<int>(p.category), 3)},
        };
        if (p.vspeed_mps)
            o.insert(QStringLiteral("Vsi"),
                     static_cast<int>(std::lround(*p.vspeed_mps / kMetersPerFoot * 60.0)));
        ac.append(o);
    }
    const QJsonObject root{
        {QStringLiteral("acList"), ac},
        {QStringLiteral("totalAc"), static_cast<int>(list.size())},
        {QStringLiteral("lastDv"), QString::number(static_cast<long long>(ms(t)))},
        {QStringLiteral("stm"), ms(t)},
    };
    return json(QJsonDocument(root));
}

Reply Endpoints::version() const
{
    // JsonConvert.SerializeObject(Application.ProductVersion): a JSON string
    return {.status = 200, .mime = kJsonMime.toByteArray(), .body = jsonString(qs(kVersion)).toUtf8()};
}

Reply Endpoints::bands() const
{
    QJsonArray a;
    for (const Band b : bands::kAll)
        a.append(qs(bands::label(b)));
    return {.status = 200,
            .mime = kJsonMime.toByteArray(),
            .body = QJsonDocument(a).toJson(QJsonDocument::Compact)};
}

Reply Endpoints::bandValues() const
{
    QJsonArray a;
    for (const Band b : bands::kAll)
        a.append(QJsonObject{{QStringLiteral("Name"), qs(bands::label(b))},
                             {QStringLiteral("Value"), static_cast<int>(b)}});
    return {.status = 200,
            .mime = kJsonMime.toByteArray(),
            .body = QJsonDocument(a).toJson(QJsonDocument::Compact)};
}

Reply Endpoints::aircraftCategories() const
{
    QJsonArray a;
    for (const PlaneCategory c : {PlaneCategory::None, PlaneCategory::Light, PlaneCategory::Medium,
                                  PlaneCategory::Heavy, PlaneCategory::SuperHeavy})
        a.append(QJsonObject{{QStringLiteral("Name"), qs(planecategory::label(c))},
                             {QStringLiteral("Value"), static_cast<int>(c)}});
    return {.status = 200,
            .mime = kJsonMime.toByteArray(),
            .body = QJsonDocument(a).toJson(QJsonDocument::Compact)};
}

Reply Endpoints::location(const Query &q)
{
    const QString call = q.value(QStringLiteral("CALL"));
    const QString loc = q.value(QStringLiteral("LOC"));
    const QString best = q.value(QStringLiteral("BESTCASEELEVATION"));
    if (!best.isEmpty() && best != u"TRUE" && best != u"FALSE")
        return text(QStringLiteral("Error: %1 is not a valid value for best case elevation (true, false)!")
                        .arg(best));
    if (!callsign::isValid(ss(call)))
        return text(notValid(call, "callsign"));
    const bool best_case = best.isEmpty() ? m_config.service.settings.best_case_elevation : best == u"TRUE";

    if (loc == u"ALL") {
        QJsonArray a;
        if (const st::StationDatabase *db = stationDb()) {
            if (auto all = db->findAll(ss(call))) {
                for (const st::Location &l : *all)
                    a.append(siteJson(st::resolveSite(l, m_elevation, best_case, stepWidthM())));
            }
        }
        return json(QJsonDocument(a));
    }
    if (!loc.isEmpty() && !maidenhead::isValid(ss(loc)))
        return text(notValid(loc, "Maidenhead locator"));
    const auto site = locationFind(ss(call), ss(loc), best_case);
    // D40: an unknown call answers null (upstream threw and sent nothing)
    if (!site)
        return {.status = 200, .mime = kJsonMime.toByteArray(), .body = QByteArrayLiteral("null")};
    return json(QJsonDocument(siteJson(*site)));
}

Reply Endpoints::qrv(const Query &q)
{
    const QString call = q.value(QStringLiteral("CALL"));
    const QString loc = q.value(QStringLiteral("LOC"));
    const QString bandstr = q.value(QStringLiteral("BAND"));
    if (!callsign::isValid(ss(call)))
        return text(notValid(call, "callsign"));
    if (!maidenhead::isValid(ss(loc)))
        return text(notValid(loc, "Maidenhead locator"));
    const Band band = bandstr.isEmpty() ? m_config.default_band : bands::parseLabel(ss(bandstr));
    if (band == Band::None)
        return text(notValid(bandstr, "band value"));
    const QString missing = QStringLiteral("Error: QRV info not found in database!");
    const st::StationDatabase *db = stationDb();
    if (!db)
        return text(missing);
    if (band != Band::All) {
        const auto found = db->findQrv(ss(call), ss(loc), band);
        if (!found || !*found)
            return text(missing);
        return json(QJsonDocument(qrvJson(**found)));
    }
    const auto all = db->qrvs(ss(call), ss(loc));
    if (!all || all->empty())
        return text(missing);
    QJsonArray a;
    for (const st::Qrv &r : *all)
        a.append(qrvJson(r));
    return json(QJsonDocument(a));
}

namespace {

/// The parameters of /elevationpath.json and /propagationpath.json.
struct PathParams {
    QString mycall, myloc, dxcall, dxloc;
    std::optional<double> mylat, mylon, dxlat, dxlon;
    Band band = Band::None;
};

/// Parse and check as upstream, in upstream's order; an error text on failure.
std::variant<PathParams, QString> pathParams(const Query &q, Band default_band)
{
    PathParams p;
    p.mycall = q.value(QStringLiteral("MYCALL"));
    p.dxcall = q.value(QStringLiteral("DXCALL"));
    p.myloc = q.value(QStringLiteral("MYLOC"));
    p.dxloc = q.value(QStringLiteral("DXLOC"));
    if (!callsign::isValid(ss(p.mycall)))
        return notValid(p.mycall, "callsign");
    if (!callsign::isValid(ss(p.dxcall)))
        return notValid(p.dxcall, "callsign");
    const auto number = [&q](const char *key, double limit, const char *what, std::optional<double> &out) {
        const auto r = numberParam(q.value(QString::fromLatin1(key)), limit, what);
        out = r.value;
        return r.error;
    };
    if (QString e = number("MYLAT", 90.0, "latitude", p.mylat); !e.isEmpty())
        return e;
    if (QString e = number("MYLON", 180.0, "longitude", p.mylon); !e.isEmpty())
        return e;
    if (!p.myloc.isEmpty() && !maidenhead::isValid(ss(p.myloc)))
        return notValid(p.myloc, "Maidenhead locator");
    if (QString e = number("DXLAT", 90.0, "latitude", p.dxlat); !e.isEmpty())
        return e;
    if (QString e = number("DXLON", 180.0, "longitude", p.dxlon); !e.isEmpty())
        return e;
    if (!p.dxloc.isEmpty() && !maidenhead::isValid(ss(p.dxloc)))
        return notValid(p.dxloc, "Maidenhead locator");
    // D42: an optional BAND; upstream always used the GUI's band here
    const QString bandstr = q.value(QStringLiteral("BAND"));
    p.band = bandstr.isEmpty() ? default_band : bands::parseLabel(ss(bandstr));
    if (p.band == Band::None || p.band == Band::All)
        return notValid(bandstr, "band value");
    return p;
}

} // namespace

Reply Endpoints::elevationPath(const Query &q)
{
    auto parsed = pathParams(q, m_config.default_band);
    if (const auto *e = std::get_if<QString>(&parsed))
        return text(*e);
    const PathParams &p = std::get<PathParams>(parsed);
    const bool best = m_config.service.settings.best_case_elevation;

    // try the database if lat/lon are not given
    std::optional<st::StationSite> mysite;
    geo::GeoPoint my;
    if (!p.mylat || !p.mylon) {
        mysite = locationFind(ss(p.mycall), ss(p.myloc), best);
        if (!mysite)
            return text(QStringLiteral("Error: MyLocation not found in database!"));
        my = mysite->location.position;
    } else {
        my = {.lat_deg = *p.mylat, .lon_deg = *p.mylon};
    }
    std::optional<st::StationSite> dxsite;
    geo::GeoPoint dx;
    if (!p.dxlat || !p.dxlon) {
        dxsite = locationFind(ss(p.dxcall), ss(p.dxloc), best);
        if (!dxsite)
            return text(QStringLiteral("Error: DXLocation not found in database!"));
        dx = dxsite->location.position;
    } else {
        dx = {.lat_deg = *p.dxlat, .lon_deg = *p.dxlon};
    }
    const auto myloc6 = locatorOf(my);
    const auto dxloc6 = locatorOf(dx);
    if (!myloc6 || !dxloc6)
        return {.status = 200, .mime = kJsonMime.toByteArray(), .body = {}};
    const st::Qrv myqrv = qrvFor(ss(p.mycall), *myloc6, p.band);
    const st::Qrv dxqrv = qrvFor(ss(p.dxcall), *dxloc6, p.band);

    const auto path = elevation::createElevationPath(my, dx, stepWidthM(), m_elevation);
    if (!path) // upstream: an empty answer
        return {.status = 200, .mime = kJsonMime.toByteArray(), .body = {}};
    QJsonArray samples;
    for (const double e : path->elevation_m)
        samples.append(toShort(e));
    const QJsonObject o{
        {QStringLiteral("Bearing12"), num(path->bearing12Deg())},
        {QStringLiteral("Bearing21"), num(path->bearing21Deg())},
        {QStringLiteral("Distance"), num(path->distanceKm())},
        {QStringLiteral("Lat1"), num(path->p1.lat_deg)},
        {QStringLiteral("Lon1"), num(path->p1.lon_deg)},
        {QStringLiteral("Lat2"), num(path->p2.lat_deg)},
        {QStringLiteral("Lon2"), num(path->p2.lon_deg)},
        {QStringLiteral("StepWidth"), num(path->step_width_m)},
        {QStringLiteral("Count"), static_cast<int>(path->count())},
        {QStringLiteral("Path"), samples},
        {QStringLiteral("Valid"), path->valid},
        {QStringLiteral("Selected"), false},
        // upstream: null when the position came as lat/lon
        {QStringLiteral("Location1"), mysite ? QJsonValue(siteJson(*mysite)) : QJsonValue()},
        {QStringLiteral("Location2"), dxsite ? QJsonValue(siteJson(*dxsite)) : QJsonValue()},
        {QStringLiteral("QRV1"), qrvJson(myqrv)},
        {QStringLiteral("QRV2"), qrvJson(dxqrv)},
        {QStringLiteral("LastUpdated"), isoTime(now())},
    };
    return json(QJsonDocument(o));
}

Reply Endpoints::propagationPath(const Query &q)
{
    auto parsed = pathParams(q, m_config.default_band);
    if (const auto *e = std::get_if<QString>(&parsed))
        return text(*e);
    const PathParams &p = std::get<PathParams>(parsed);
    const bool best = m_config.service.settings.best_case_elevation;

    // a position (given, or from the database) becomes its 6-character
    // locator, then LocationFindOrCreate (inside NearestService)
    const auto position = [&](const QString &call, const QString &loc, std::optional<double> lat,
                              std::optional<double> lon) -> std::optional<geo::GeoPoint> {
        if (lat && lon)
            return geo::GeoPoint{.lat_deg = *lat, .lon_deg = *lon};
        const auto site = locationFind(ss(call), ss(loc), best);
        if (!site)
            return std::nullopt;
        return site->location.position;
    };
    const auto my = position(p.mycall, p.myloc, p.mylat, p.mylon);
    if (!my)
        return text(QStringLiteral("Error: MyLocation not found in database!"));
    const auto dx = position(p.dxcall, p.dxloc, p.dxlat, p.dxlon);
    if (!dx)
        return text(QStringLiteral("Error: DXLocation not found in database!"));
    const auto myloc6 = locatorOf(*my);
    const auto dxloc6 = locatorOf(*dx);
    if (!myloc6 || !dxloc6)
        return {.status = 200, .mime = kJsonMime.toByteArray(), .body = {}};

    const PathQuery query{.band = p.band,
                          .my = {.call = ss(p.mycall), .loc = *myloc6},
                          .dx = {.call = ss(p.dxcall), .loc = *dxloc6}};
    const auto r = m_service.path(query);
    if (!r)
        return text(QStringLiteral("Error: %1").arg(r.error().message));
    const propagation::PropagationPath &path = r->path;
    const auto &ends = path.endpoints();
    const auto &set = path.settings();
    const QJsonObject o{
        {QStringLiteral("Bearing12"), num(path.bearing12Deg())},
        {QStringLiteral("Bearing21"), num(path.bearing21Deg())},
        {QStringLiteral("Distance"), num(path.distanceKm())},
        {QStringLiteral("Lat1"), num(ends.p1.lat_deg)},
        {QStringLiteral("Lon1"), num(ends.p1.lon_deg)},
        {QStringLiteral("h1"), num(ends.h1_m)},
        {QStringLiteral("Lat2"), num(ends.p2.lat_deg)},
        {QStringLiteral("Lon2"), num(ends.p2.lon_deg)},
        {QStringLiteral("h2"), num(ends.h2_m)},
        {QStringLiteral("QRG"), num(set.qrg_ghz)},
        {QStringLiteral("Radius"), num(set.radius_km)},
        {QStringLiteral("F1_Clearance"), num(set.f1_clearance)},
        {QStringLiteral("StepWidth"), num(set.step_m)},
        {QStringLiteral("Eps1_Min"), num(path.epsilonMin().eps1_min_rad)},
        {QStringLiteral("Eps2_Min"), num(path.epsilonMin().eps2_min_rad)},
        {QStringLiteral("Valid"), path.isValid() && r->complete},
        {QStringLiteral("Selected"), false},
        {QStringLiteral("LocalObstructed"), path.isLocallyObstructed()},
        // upstream: double.MinValue without a local obstruction
        {QStringLiteral("LocalObstruction"), num(path.localObstructionRad().value_or(-kDoubleMax))},
        {QStringLiteral("Location1"), siteJson(r->my.site)},
        {QStringLiteral("Location2"), siteJson(r->dx.site)},
        {QStringLiteral("QRV1"), qrvJson(r->my.qrv)},
        {QStringLiteral("QRV2"), qrvJson(r->dx.qrv)},
        {QStringLiteral("LastUpdated"), isoTime(now())},
    };
    return json(QJsonDocument(o));
}

Reply Endpoints::nearestPlanes(const Query &q)
{
    const QString mycall = q.value(QStringLiteral("MYCALL"));
    const QString myloc = q.value(QStringLiteral("MYLOC"));
    const QString dxcall = q.value(QStringLiteral("DXCALL"));
    const QString dxloc = q.value(QStringLiteral("DXLOC"));
    const QString bandstr = q.value(QStringLiteral("BAND"));
    if (!callsign::isValid(ss(mycall)))
        return text(notValid(mycall, "callsign"));
    if (!callsign::isValid(ss(dxcall)))
        return text(notValid(dxcall, "callsign"));
    if (!myloc.isEmpty() && !maidenhead::isValid(ss(myloc)))
        return text(notValid(myloc, "Maidenhead locator"));
    if (!dxloc.isEmpty() && !maidenhead::isValid(ss(dxloc)))
        return text(notValid(dxloc, "Maidenhead locator"));
    const Band band = bandstr.isEmpty() ? m_config.default_band : bands::parseLabel(ss(bandstr));
    if (band == Band::None || band == Band::All)
        return text(notValid(bandstr, "band value"));
    const bool best = m_config.service.settings.best_case_elevation;
    const auto my = locationFind(ss(mycall), ss(myloc), best);
    if (!my)
        return text(QStringLiteral("Error: MyLocation not found in database!"));
    const auto dx = locationFind(ss(dxcall), ss(dxloc), best);
    if (!dx)
        return text(QStringLiteral("Error: DXLocation not found in database!"));

    const PathQuery query{.band = band,
                          .my = {.call = ss(mycall), .loc = my->location.loc},
                          .dx = {.call = ss(dxcall), .loc = dx->location.loc}};
    const auto r = m_service.nearest(query, now());
    if (!r)
        return text(QStringLiteral("Error: %1").arg(r.error().message));
    QJsonArray a;
    for (const aircraft::NearestPlane &n : r->planes)
        a.append(planeJson(n));
    return json(QJsonDocument(a));
}

Reply Endpoints::airports() const
{
    const std::vector<aircraft::Airport> list =
        m_config.airports
            ? m_config.airports()
            : readAirports(dataDir().isEmpty() ? QString()
                                               : aircraft::AircraftDatabase::defaultFile(dataDir()));
    QJsonArray a;
    for (const aircraft::Airport &ap : list)
        a.append(QJsonObject{
            {QStringLiteral("ICAO"), qs(ap.icao)},
            {QStringLiteral("IATA"), qs(ap.iata)},
            {QStringLiteral("Lat"), num(ap.position.lat_deg)},
            {QStringLiteral("Lon"), num(ap.position.lon_deg)},
            {QStringLiteral("Alt"), num(ap.alt_m)},
            {QStringLiteral("Airport"), qs(ap.name)},
            {QStringLiteral("Country"), qs(ap.country)},
            {QStringLiteral("LastUpdated"), isoTime(ap.last_updated)},
        });
    return {.status = 200,
            .mime = kJsonMime.toByteArray(),
            .body = QJsonDocument(a).toJson(QJsonDocument::Compact)};
}

Reply Endpoints::planeFeedSettings() const
{
    // a list of KeyValuePair<string, object> with "Key" renamed to "Name"
    QJsonArray a;
    if (m_config.plane_feeds) {
        const auto feeds = m_config.plane_feeds();
        for (std::size_t i = 0; i < feeds.size() && i < 3; ++i)
            a.append(QJsonObject{{QStringLiteral("Name"), feeds[i].name},
                                 {QStringLiteral("Value"), scrubSecrets(feeds[i].settings)}});
    }
    return {.status = 200,
            .mime = kJsonMime.toByteArray(),
            .body = QJsonDocument(a).toJson(QJsonDocument::Compact)};
}

Reply Endpoints::settings() const
{
    static const QJsonObject kTemplate =
        QJsonDocument::fromJson(upstreamSettingsTemplate().toByteArray()).object();
    QJsonObject o = kTemplate;
    const Settings &s = m_config.service.settings;
    const auto model = m_config.service.model;
    o.insert(QStringLiteral("Version"), qs(kVersion));
    o.insert(QStringLiteral("Band"), static_cast<int>(m_config.default_band));
    o.insert(QStringLiteral("Server_Name"), s.server_name);
    o.insert(QStringLiteral("Server_Port"), static_cast<int>(s.server_udp_port));
    o.insert(QStringLiteral("Webserver_Port"), static_cast<int>(s.web_port));
    o.insert(QStringLiteral("Path_BestCaseElevation"), s.best_case_elevation);
    // JetSked's models fill upstream's ELEVATIONMODEL slots, with the same numbers
    o.insert(QStringLiteral("ElevationModel"), static_cast<int>(model));
    o.insert(QStringLiteral("Elevation_GLOBE_Enabled"), model == elevation::Model::Globe);
    o.insert(QStringLiteral("Elevation_SRTM3_Enabled"), model == elevation::Model::Glo90);
    o.insert(QStringLiteral("Elevation_SRTM1_Enabled"), model == elevation::Model::Glo30);
    o.insert(QStringLiteral("Planes_MaxAlt"),
             static_cast<int>(std::lround(m_config.service.params.max_alt_m)));
    o.insert(QStringLiteral("Planes_Filter_Max_Circumcircle"),
             static_cast<int>(std::lround(m_config.service.params.max_radius_km)));

    // BandSettings is a DataTable: an array of rows keyed by column name
    QJsonArray band_rows;
    for (const Band b : bands::kAll) {
        const BandSetting bs = defaultBandSetting(b);
        band_rows.append(QJsonObject{
            {QStringLiteral("BAND"), qs(bands::label(b))},
            {QStringLiteral("K-FACTOR"), num(bs.k_factor)},
            {QStringLiteral("F1-CLEARANCE"), num(bs.f1_clearance)},
            {QStringLiteral("GROUNDCLEARANCE"), num(bs.ground_clearance_m)},
            {QStringLiteral("MAXDISTANCE"), num(bs.max_distance_km)},
            {QStringLiteral("MAXSQUINT"), num(bs.max_squint)},
            {QStringLiteral("MAXELEVATION"), num(bs.max_elevation)},
        });
    }
    o.insert(QStringLiteral("Path_Band_Settings"), band_rows);

    // docs/map-providers.md: OSM first, OpenTopoMap second, no shipped keys
    const auto provider = [](const char *name, const char *url, const char *attribution, int max_zoom) {
        return QJsonObject{
            {QStringLiteral("Name"), QString::fromLatin1(name)},
            {QStringLiteral("URL"), QString::fromLatin1(url)},
            {QStringLiteral("Attribution"), QString::fromUtf8(attribution)},
            {QStringLiteral("MinZoom"), 1},
            {QStringLiteral("MaxZoom"), max_zoom},
            {QStringLiteral("APIKey"), QJsonValue()},
        };
    };
    o.insert(
        QStringLiteral("Map_Providers"),
        QJsonArray{provider("OpenStreetMap", "https://tile.openstreetmap.org/{z}/{x}/{y}.png",
                            "Data © <a href=\"https://www.openstreetmap.org/copyright\">OpenStreetMap</a> "
                            "contributors",
                            19),
                   provider("OpenTopoMap", "https://{s}.tile.opentopomap.org/{z}/{x}/{y}.png",
                            "Map © <a href=\"https://opentopomap.org/\">OpenTopoMap</a> (CC-BY-SA), Data © "
                            "<a href=\"https://www.openstreetmap.org/copyright\">OpenStreetMap</a> "
                            "contributors",
                            17)});

    QStringList feeds;
    if (m_config.plane_feeds) {
        for (const WebPlaneFeed &f : m_config.plane_feeds())
            feeds.append(f.name);
    }
    for (int i = 0; i < 3; ++i)
        o.insert(QStringLiteral("Planes_PlaneFeed%1").arg(i + 1),
                 i < feeds.size() ? feeds.at(i) : QStringLiteral("[none]"));

    return json(QJsonDocument(scrubSecrets(o).toObject()));
}

} // namespace jetsked::net::web
