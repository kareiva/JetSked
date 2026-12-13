// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/appcore/settings_import.h"

#include "jetsked/core/callsign.h"
#include "jetsked/core/maidenhead.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QXmlStreamReader>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace jetsked::appcore {

namespace {

/// Upstream setting name → value. XML text becomes a string, XML arrays
/// (ArrayOf…) become arrays of strings or objects; JSON values stay as they are.
using Values = std::map<QString, QJsonValue>;

/// SHA-256 of the Thunderforest key in upstream's MapProviders.GetAll();
/// the key itself is not repeated here.
constexpr QLatin1StringView kUpstreamThunderforestKeySha256{
    "e75e16a833d846cd7ca192be866353a19d6ee0882b4f8486a47afef06eb990d2"};

constexpr QLatin1StringView kSection{"AirScout.Properties.Settings"};

// --- XML ------------------------------------------------------------------

/// The element the reader is on, read to its end.
QJsonValue readElement(QXmlStreamReader &r)
{
    const QString name = r.name().toString();
    QString text;
    std::vector<std::pair<QString, QJsonValue>> children;
    while (r.readNext() != QXmlStreamReader::Invalid) {
        if (r.isEndElement())
            break;
        if (r.isCharacters())
            text += r.text();
        else if (r.isStartElement()) {
            QString child = r.name().toString();
            children.emplace_back(std::move(child), readElement(r));
        }
    }
    if (children.empty())
        return text;
    if (name.startsWith(QLatin1StringView("ArrayOf"))) {
        QJsonArray a;
        for (const auto &c : children)
            a.append(c.second);
        return a;
    }
    QJsonObject o;
    for (const auto &c : children)
        o.insert(c.first, c.second);
    return o;
}

/// The <value> of a <setting>, read to the end of the setting.
QJsonValue readSettingValue(QXmlStreamReader &r)
{
    QJsonValue v = QString();
    while (r.readNextStartElement()) {
        if (r.name() != QLatin1StringView("value")) {
            r.skipCurrentElement();
            continue;
        }
        QString text;
        bool found_child = false;
        while (r.readNext() != QXmlStreamReader::Invalid) {
            if (r.isEndElement())
                break;
            if (r.isCharacters())
                text += r.text();
            else if (r.isStartElement()) {
                v = readElement(r); // serializeAs="Xml": one root element
                found_child = true;
            }
        }
        if (!found_child)
            v = text;
    }
    return v;
}

Result<Values> parseUserConfig(QByteArrayView xml)
{
    QXmlStreamReader r(xml.toByteArray());
    Values values;
    bool section = false;
    while (!r.atEnd()) {
        r.readNext();
        if (!r.isStartElement())
            continue;
        if (r.name() == kSection) {
            section = true;
            while (r.readNextStartElement()) {
                if (r.name() != QLatin1StringView("setting")) {
                    r.skipCurrentElement();
                    continue;
                }
                const QString name = r.attributes().value(QLatin1StringView("name")).toString();
                values[name] = readSettingValue(r);
            }
        }
    }
    if (r.hasError())
        return fail(
            QStringLiteral("not a valid user.config: %1 (line %2)").arg(r.errorString()).arg(r.lineNumber()));
    if (!section)
        return fail(QStringLiteral("no %1 section in user.config").arg(QString(kSection)));
    return values;
}

// --- JSON -----------------------------------------------------------------

Result<Values> parseMonoJson(QByteArrayView json)
{
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json.toByteArray(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return fail(QStringLiteral("not a settings JSON object: %1").arg(err.errorString()));
    Values values;
    const QJsonObject o = doc.object();
    for (auto it = o.begin(); it != o.end(); ++it) {
        // each value is itself JSON text (JsonConvert.SerializeObject per setting);
        // wrap it so scalars parse too
        const QByteArray inner = it.value().toString().toUtf8();
        QJsonParseError e{};
        const QJsonDocument d = QJsonDocument::fromJson(QByteArray("[") + inner + QByteArray("]"), &e);
        if (e.error != QJsonParseError::NoError || !d.isArray() || d.array().size() != 1)
            continue;
        values[it.key()] = d.array().at(0);
    }
    return values;
}

// --- values ---------------------------------------------------------------

std::optional<QString> text(const Values &v, const QString &key)
{
    const auto it = v.find(key);
    if (it == v.end())
        return std::nullopt;
    const QJsonValue &j = it->second;
    if (j.isString())
        return j.toString().trimmed();
    if (j.isBool())
        return j.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    if (j.isDouble())
        return QString::number(j.toDouble(), 'g', 17);
    return std::nullopt;
}

std::optional<double> number(const Values &v, const QString &key)
{
    const auto t = text(v, key);
    if (!t)
        return std::nullopt;
    bool ok = false;
    const double d = t->toDouble(&ok); // always the C locale
    if (!ok || !std::isfinite(d))
        return std::nullopt;
    return d;
}

std::optional<bool> boolean(const Values &v, const QString &key)
{
    const auto t = text(v, key);
    if (!t)
        return std::nullopt;
    if (t->compare(QLatin1StringView("true"), Qt::CaseInsensitive) == 0)
        return true;
    if (t->compare(QLatin1StringView("false"), Qt::CaseInsensitive) == 0)
        return false;
    return std::nullopt;
}

class Mapper {
public:
    Mapper(const Values &v, ImportResult &r) : m_v(v), m_r(r) {}

    template <typename F> void take(const char *key, F &&apply)
    {
        const QString k = QString::fromLatin1(key);
        if (!m_v.contains(k))
            return;
        if (apply(k))
            m_r.imported << k;
        else
            m_r.warnings << QStringLiteral("%1: unusable value").arg(k);
    }

private:
    const Values &m_v;
    ImportResult &m_r;
};

std::optional<Band> parseBand(const QString &t)
{
    if (auto b = bands::parseEnumName(t.toStdString()); b && *b != Band::None && *b != Band::All)
        return b;
    bool ok = false;
    const int mhz = t.toInt(&ok); // Newtonsoft writes enums as numbers
    if (!ok)
        return std::nullopt;
    for (const Band b : bands::kAll)
        if (static_cast<int>(b) == mhz)
            return b;
    return std::nullopt;
}

/// ELEVATIONMODEL (name or number) → JetSked's model; ASTER maps to the
/// Copernicus model of the same resolution (ASTER is not offered, D1).
std::optional<QString> parseElevationModel(const QString &t)
{
    static constexpr std::array<std::pair<const char *, const char *>, 5> map{{{"GLOBE", "globe"},
                                                                               {"SRTM3", "glo90"},
                                                                               {"SRTM1", "glo30"},
                                                                               {"ASTER3", "glo90"},
                                                                               {"ASTER1", "glo30"}}};
    bool ok = false;
    const int n = t.toInt(&ok);
    for (std::size_t i = 0; i < map.size(); ++i) {
        if ((ok && std::cmp_equal(n, i + 1)) ||
            t.compare(QLatin1StringView(map[i].first), Qt::CaseInsensitive) == 0)
            return QString::fromLatin1(map[i].second);
    }
    return std::nullopt;
}

std::optional<PlaneCategory> parseCategory(const QString &t)
{
    static constexpr std::array<const char *, 5> names{"NONE", "LIGHT", "MEDIUM", "HEAVY", "SUPERHEAVY"};
    bool ok = false;
    const int n = t.toInt(&ok);
    for (std::size_t i = 0; i < names.size(); ++i)
        if ((ok && std::cmp_equal(n, i)) || t.compare(QLatin1StringView(names[i]), Qt::CaseInsensitive) == 0)
            return static_cast<PlaneCategory>(i);
    return std::nullopt;
}

/// Port of the Settings rule for [server] name.
bool validServerName(const QString &s)
{
    if (s.isEmpty() || s.size() > 16)
        return false;
    return std::ranges::all_of(s, [](QChar c) {
        return c.unicode() > 0x20 && c.unicode() < 0x7f && c != QLatin1Char('"') && c != QLatin1Char('\'');
    });
}

std::optional<quint16> port(const Values &v, const QString &k)
{
    const auto n = number(v, k);
    if (!n || *n < 1 || *n > 65535 || *n != std::floor(*n))
        return std::nullopt;
    return static_cast<quint16>(*n);
}

std::optional<geo::GeoPoint> position(const Values &v, const char *lat, const char *lon)
{
    const auto a = number(v, QString::fromLatin1(lat));
    const auto b = number(v, QString::fromLatin1(lon));
    if (!a || !b)
        return std::nullopt;
    const geo::GeoPoint p{.lat_deg = *a, .lon_deg = *b};
    if (!geo::isValid(p))
        return std::nullopt;
    return p;
}

QString field(const QJsonObject &o, const char *key)
{
    return o.value(QLatin1StringView(key)).toVariant().toString().trimmed();
}

bool flag(const QJsonObject &o, const char *key)
{
    const QJsonValue v = o.value(QLatin1StringView(key));
    if (v.isBool())
        return v.toBool();
    return v.toString().trimmed().compare(QLatin1StringView("true"), Qt::CaseInsensitive) == 0;
}

std::string upperStd(const QString &s)
{
    return s.trimmed().toUpper().toStdString();
}

ImportResult apply(const Values &values, const Settings &base)
{
    ImportResult r;
    r.settings = base;
    Mapper m(values, r);
    const Values &v = values;

    // --- Settings ---
    m.take("ElevationModel", [&](const QString &k) {
        const auto t = text(v, k);
        if (t &&
            (t->compare(QLatin1StringView("NONE"), Qt::CaseInsensitive) == 0 || *t == QLatin1StringView("0")))
            return true; // nothing chosen: keep JetSked's default
        const auto model = t ? parseElevationModel(*t) : std::nullopt;
        if (model)
            r.settings.elevation_model = *model;
        return model.has_value();
    });
    m.take("Path_BestCaseElevation", [&](const QString &k) {
        const auto b = boolean(v, k);
        if (b)
            r.settings.best_case_elevation = *b;
        return b.has_value();
    });
    m.take("Server_Name", [&](const QString &k) {
        const auto t = text(v, k);
        if (!t || !validServerName(*t))
            return false;
        r.settings.server_name = *t;
        return true;
    });
    m.take("Server_Port", [&](const QString &k) {
        const auto p = port(v, k);
        if (p)
            r.settings.server_udp_port = *p;
        return p.has_value();
    });
    m.take("Webserver_Port", [&](const QString &k) {
        const auto p = port(v, k);
        if (p)
            r.settings.web_port = *p;
        return p.has_value();
    });
    // the web server's bind address is not taken: upstream bound to every
    // interface, JetSked defaults to loopback (D4)

    // --- stations ---
    m.take("MyCall", [&](const QString &k) {
        r.my_call = upperStd(text(v, k).value_or(QString()));
        return callsign::isValid(r.my_call);
    });
    m.take("DXCall", [&](const QString &k) {
        r.dx_call = upperStd(text(v, k).value_or(QString()));
        return callsign::isValid(r.dx_call);
    });
    if (v.contains(QStringLiteral("MyLat")) || v.contains(QStringLiteral("MyLon"))) {
        r.my_position = position(v, "MyLat", "MyLon");
        if (r.my_position)
            r.imported << QStringLiteral("MyLat") << QStringLiteral("MyLon");
        else
            r.warnings << QStringLiteral("MyLat/MyLon: unusable value");
    }
    if (v.contains(QStringLiteral("DXLat")) || v.contains(QStringLiteral("DXLon"))) {
        r.dx_position = position(v, "DXLat", "DXLon");
        if (r.dx_position)
            r.imported << QStringLiteral("DXLat") << QStringLiteral("DXLon");
        else
            r.warnings << QStringLiteral("DXLat/DXLon: unusable value");
    }
    m.take("Band", [&](const QString &k) {
        r.band = parseBand(text(v, k).value_or(QString()));
        return r.band.has_value();
    });
    m.take("MyCalls", [&](const QString &k) {
        const QJsonValue &a = v.at(k);
        if (a.isString() && a.toString().trimmed().isEmpty())
            return true; // empty list
        if (!a.isArray())
            return false;
        for (const auto &c : a.toArray()) {
            std::string call = upperStd(c.toString());
            if (callsign::isValid(call) && !std::ranges::contains(r.my_calls, call))
                r.my_calls.push_back(std::move(call));
        }
        return true;
    });

    // --- paths and planes ---
    const auto positive = [&](const QString &k, double &out) {
        const auto n = number(v, k);
        if (!n || *n < 0)
            return false;
        out = *n;
        return true;
    };
    m.take("Path_MaxLength", [&](const QString &k) { return positive(k, r.path_max_length_km); });
    m.take("Planes_MaxAlt", [&](const QString &k) { return positive(k, r.planes.nearest.max_alt_m); });
    m.take("Planes_MaxDelta", [&](const QString &k) { return positive(k, r.planes.nearest.max_delta_m); });
    m.take("Planes_Filter_Max_Circumcircle", [&](const QString &k) {
        const auto n = number(v, k);
        if (n)
            r.planes.nearest.max_radius_km = *n;
        return n.has_value();
    });
    m.take("Planes_Filter_Min_Alt", [&](const QString &k) { return positive(k, r.planes.filter.min_alt_m); });
    m.take("Planes_Filter_Min_Category", [&](const QString &k) {
        const auto c = parseCategory(text(v, k).value_or(QString()));
        if (c)
            r.planes.filter.min_category = *c;
        return c.has_value();
    });
    m.take("Planes_Position_TTL", [&](const QString &k) {
        const auto n = number(v, k);
        if (!n || *n <= 0 || *n > 24 * 60)
            return false;
        r.planes.position_ttl = std::chrono::seconds(static_cast<long long>(*n * 60.0));
        return true;
    });
    m.take("Alarm_Activate", [&](const QString &k) {
        const auto b = boolean(v, k);
        if (b)
            r.planes.alarm.enabled = *b;
        return b.has_value();
    });
    m.take("Alarm_Distance", [&](const QString &k) { return positive(k, r.planes.alarm.distance_km); });

    // --- watch list ---
    m.take("Watchlist", [&](const QString &k) {
        const QJsonValue &a = v.at(k);
        if (a.isString() && a.toString().trimmed().isEmpty())
            return true;
        if (!a.isArray())
            return false;
        for (const auto &e : a.toArray()) {
            const QJsonObject o = e.toObject();
            WatchlistItem item{.call = upperStd(field(o, "Call")),
                               .loc = upperStd(field(o, "Loc")),
                               .checked = flag(o, "Checked"),
                               .selected = flag(o, "Selected"),
                               .out_of_range = flag(o, "OutOfRange")};
            if (callsign::isValid(item.call) && maidenhead::isValid(item.loc))
                r.watchlist.push_back(std::move(item));
        }
        return true;
    });
    m.take("Watchlist_MaxCount", [&](const QString &k) {
        const auto n = number(v, k);
        if (!n || *n < 1)
            return false;
        r.watchlist_max_count = static_cast<std::size_t>(*n);
        return true;
    });
    m.take("Watchlist_SyncWithKST", [&](const QString &k) {
        const auto b = boolean(v, k);
        if (b)
            r.watchlist_sync_with_kst = *b;
        return b.has_value();
    });
    m.take("Watchlist_Activated", [&](const QString &k) {
        const auto b = boolean(v, k);
        if (b)
            r.watchlist_activated = *b;
        return b.has_value();
    });

    // --- secrets ---
    m.take("Map_Providers", [&](const QString &k) {
        const QJsonValue &a = v.at(k);
        if (a.isString() && a.toString().trimmed().isEmpty())
            return true;
        if (!a.isArray())
            return false;
        for (const auto &e : a.toArray()) {
            const QJsonObject o = e.toObject();
            const QString key = field(o, "APIKey");
            if (key.isEmpty() ||
                !field(o, "URL").contains(QLatin1StringView("thunderforest.com"), Qt::CaseInsensitive))
                continue;
            const QByteArray hash =
                QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex();
            if (hash == QByteArrayView(kUpstreamThunderforestKeySha256))
                continue; // upstream's own key (D55)
            r.secrets[QString(kImportThunderforestKey)] = key;
        }
        return true;
    });
    return r;
}

} // namespace

Result<ImportResult> importUserConfig(QByteArrayView xml, const Settings &base)
{
    auto values = parseUserConfig(xml);
    if (!values)
        return std::unexpected(values.error());
    return apply(*values, base);
}

Result<ImportResult> importMonoJson(QByteArrayView json, const Settings &base)
{
    auto values = parseMonoJson(json);
    if (!values)
        return std::unexpected(values.error());
    return apply(*values, base);
}

Result<void> importOpenSkyConfig(QByteArrayView xml, ImportResult &into)
{
    // port of OpenSkySettings.Load: <OpenSkySettings><Property>value</Property>…
    QXmlStreamReader r(xml.toByteArray());
    if (!r.readNextStartElement() || r.name() != QLatin1StringView("OpenSkySettings"))
        return fail(QStringLiteral("not an OpenSky plugin configuration"));
    QString id;
    QString secret;
    while (r.readNextStartElement()) {
        if (r.name() == QLatin1StringView("OAuthClientID"))
            id = r.readElementText().trimmed();
        else if (r.name() == QLatin1StringView("OAuthSecret"))
            secret = r.readElementText().trimmed();
        else
            r.skipCurrentElement();
    }
    if (r.hasError())
        return fail(QStringLiteral("not a valid OpenSky configuration: %1").arg(r.errorString()));
    if (!id.isEmpty()) {
        into.opensky_client_id = id.toStdString();
        into.imported << QStringLiteral("OAuthClientID");
    }
    if (!secret.isEmpty()) {
        into.secrets[QString(kImportOpenSkySecret)] = secret;
        into.imported << QStringLiteral("OAuthSecret");
    }
    return {};
}

} // namespace jetsked::appcore
