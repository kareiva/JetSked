// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/planefeeds/readsb_feed.h"

#include "jetsked/planefeeds/http_get.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>

#include <cmath>

namespace jetsked::planefeeds {

namespace {

constexpr double kMPerFt = 0.3048;
constexpr double kMpsPerKt = 1852.0 / 3600.0;
constexpr double kMpsPerFpm = kMPerFt / 60.0;

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::planefeeds", text);
}

std::optional<double> num(const QJsonObject &o, QLatin1StringView key)
{
    const QJsonValue v = o.value(key);
    if (!v.isDouble())
        return std::nullopt;
    const double d = v.toDouble();
    return std::isfinite(d) ? std::optional(d) : std::nullopt;
}

/// The first of \p keys that is a number.
std::optional<double> firstNum(const QJsonObject &o, std::initializer_list<QLatin1StringView> keys)
{
    for (const QLatin1StringView k : keys)
        if (auto v = num(o, k))
            return v;
    return std::nullopt;
}

/// ADS-B emitter category to wake category, where it says enough.
PlaneCategory category(const QString &c)
{
    if (c == u"A1")
        return PlaneCategory::Light; // < 15500 lb
    if (c == u"A2" || c == u"A3" || c == u"A4")
        return PlaneCategory::Medium; // up to 300000 lb
    if (c == u"A5")
        return PlaneCategory::Heavy;
    return PlaneCategory::None;
}

} // namespace

Result<std::vector<PlaneReport>> parseAircraftJson(const QByteArray &json,
                                                   std::chrono::system_clock::time_point fallback_now,
                                                   std::chrono::seconds max_position_age)
{
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return fail(tr("aircraft.json: %1").arg(err.errorString()));
    const QJsonObject root = doc.object();
    // aircraft.json has "aircraft"; the readsb API (adsb.lol v2, re-api) has "ac"
    const QLatin1StringView list_key = root.value(QLatin1StringView("aircraft")).isArray()
                                           ? QLatin1StringView("aircraft")
                                           : QLatin1StringView("ac");
    if (!root.value(list_key).isArray())
        return fail(tr("aircraft.json: no \"aircraft\" array"));

    using namespace std::chrono;
    auto now = num(root, QLatin1StringView("now"));
    if (now && *now > 1e11) // the API variant counts milliseconds
        *now /= 1000.0;
    const system_clock::time_point base =
        now ? system_clock::time_point{duration_cast<system_clock::duration>(duration<double>(*now))}
            : fallback_now;

    std::vector<PlaneReport> out;
    for (const QJsonValue v : root.value(list_key).toArray()) {
        if (!v.isObject())
            continue;
        const QJsonObject a = v.toObject();
        const QString hex = a.value(QLatin1StringView("hex")).toString().trimmed();
        if (hex.startsWith(u'~')) // not an ICAO address
            continue;
        const auto lat = num(a, QLatin1StringView("lat"));
        const auto lon = num(a, QLatin1StringView("lon"));
        const auto track = firstNum(a, {QLatin1StringView("track"), QLatin1StringView("true_heading")});
        const auto speed = firstNum(a, {QLatin1StringView("gs"), QLatin1StringView("speed")});
        if (!lat || !lon || !track || !speed)
            continue;
        const double age =
            firstNum(a, {QLatin1StringView("seen_pos"), QLatin1StringView("seen")}).value_or(0.0);
        if (age < 0.0 || age > static_cast<double>(max_position_age.count()))
            continue;

        PlaneReport r;
        // readsb "alt_baro" / dump1090 "altitude": feet or the string "ground"
        const QJsonValue alt = a.contains(QLatin1StringView("alt_baro"))
                                   ? a.value(QLatin1StringView("alt_baro"))
                                   : a.value(QLatin1StringView("altitude"));
        if (alt.isString() && alt.toString() == u"ground") {
            r.on_ground = true;
        } else if (alt.isDouble()) {
            r.plane.alt_m = alt.toDouble() * kMPerFt;
        } else if (const auto geom = num(a, QLatin1StringView("alt_geom"))) {
            r.plane.alt_m = *geom * kMPerFt;
        } else {
            continue; // no altitude
        }
        if (a.value(QLatin1StringView("ground")).toBool(false))
            r.on_ground = true;

        r.plane.time = base - duration_cast<system_clock::duration>(duration<double>(age));
        r.plane.hex = hex.toUpper().toStdString();
        r.plane.call = a.value(QLatin1StringView("flight")).toString().trimmed().toUpper().toStdString();
        r.plane.reg = a.value(QLatin1StringView("r")).toString().trimmed().toStdString();
        r.plane.type = a.value(QLatin1StringView("t")).toString().trimmed().toStdString();
        r.plane.position = {.lat_deg = *lat, .lon_deg = *lon};
        r.plane.track_deg = *track;
        r.plane.speed_mps = *speed * kMpsPerKt;
        if (const auto vs = firstNum(a, {QLatin1StringView("baro_rate"), QLatin1StringView("geom_rate"),
                                         QLatin1StringView("vert_rate")}))
            r.plane.vspeed_mps = *vs * kMpsPerFpm;
        r.plane.category = category(a.value(QLatin1StringView("category")).toString());
        out.push_back(std::move(r));
    }
    return out;
}

ReadsbFeed::ReadsbFeed(QUrl url) : m_url(std::move(url)) {}

QString ReadsbFeed::name() const
{
    return QStringLiteral("readsb / dump1090 / tar1090");
}

QString ReadsbFeed::version() const
{
    return QStringLiteral("1.0");
}

QString ReadsbFeed::info() const
{
    return tr("Planes from your own ADS-B receiver (aircraft.json of readsb, dump1090 or tar1090).");
}

QString ReadsbFeed::disclaimer() const
{
    return {}; // the user's own receiver: no third-party terms
}

QJsonObject ReadsbFeed::settings() const
{
    return QJsonObject{{QStringLiteral("url"), m_url.toString()}};
}

void ReadsbFeed::setSettings(const QJsonObject &settings)
{
    m_url = QUrl(settings.value(QLatin1StringView("url")).toString());
}

QUrl ReadsbFeed::aircraftJsonUrl(const QUrl &url)
{
    if (url.path().endsWith(u".json"))
        return url;
    QUrl out = url;
    QString path = url.path();
    if (!path.endsWith(u'/'))
        path += u'/';
    out.setPath(path + QStringLiteral("data/aircraft.json"));
    return out;
}

Result<PollResult> ReadsbFeed::poll(const FeedArgs & /*args*/, const std::stop_token &stop)
{
    const QUrl url = aircraftJsonUrl(m_url);
    auto r = httpGet(url, stop);
    if (!r)
        return std::unexpected(r.error());
    if (r->status == 429 || r->status == 503)
        return PollResult{.reports = {}, .retry_after = r->retry_after.value_or(std::chrono::seconds{30})};
    if (r->status != 200)
        return fail(tr("%1: HTTP status %2").arg(url.toDisplayString()).arg(r->status));
    auto reports = parseAircraftJson(r->body, std::chrono::system_clock::now());
    if (!reports)
        return std::unexpected(reports.error());
    return PollResult{.reports = std::move(*reports), .retry_after = std::nullopt};
}

} // namespace jetsked::planefeeds
