// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/planefeeds/opensky_feed.h"

#include "jetsked/planefeeds/http_get.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace jetsked::planefeeds {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::planefeeds", text);
}

std::optional<double> num(const QJsonArray &a, qsizetype i)
{
    const QJsonValue v = a.at(i);
    if (!v.isDouble())
        return std::nullopt;
    const double d = v.toDouble();
    return std::isfinite(d) ? std::optional(d) : std::nullopt;
}

/// OpenSky's emitter categories (extended=1) to upstream's coarse ones.
PlaneCategory category(int c)
{
    switch (c) {
    case 2: // light, < 15 500 lbs
        return PlaneCategory::Light;
    case 3: // small, 15 500–75 000 lbs
    case 4: // large, 75 000–300 000 lbs
        return PlaneCategory::Medium;
    case 5: // high vortex large (B757)
    case 6: // heavy, > 300 000 lbs
        return PlaneCategory::Heavy;
    default: return PlaneCategory::None;
    }
}

QByteArray formValue(const QString &v)
{
    return QUrl::toPercentEncoding(v);
}

} // namespace

double openSkyAreaSqDeg(const geo::GeoRect &box) noexcept
{
    const double lat = std::max(0.0, box.max_lat_deg - box.min_lat_deg);
    const double lon =
        box.min_lon_deg > box.max_lon_deg ? 360.0 : box.max_lon_deg - box.min_lon_deg; // see poll()
    return lat * lon;
}

int openSkyCreditsPerRequest(const geo::GeoRect &box) noexcept
{
    const double area = openSkyAreaSqDeg(box);
    if (area <= 25.0)
        return 1;
    if (area <= 100.0)
        return 2;
    if (area <= 400.0)
        return 3;
    return 4;
}

OpenSkyEstimate openSkyDailyEstimate(const geo::GeoRect &box, std::chrono::seconds interval) noexcept
{
    constexpr std::int64_t kDay = 86'400; // seconds
    const std::int64_t every = std::max<std::int64_t>(1, interval.count());
    OpenSkyEstimate e;
    e.area_sq_deg = openSkyAreaSqDeg(box);
    e.credits_per_request = openSkyCreditsPerRequest(box);
    e.requests_per_day = static_cast<int>((kDay + every - 1) / every);
    e.credits_per_day = e.requests_per_day * e.credits_per_request;
    e.over_quota = e.credits_per_day > kOpenSkyDailyCredits;
    e.near_quota = e.credits_per_day * 10 > kOpenSkyDailyCredits * 9;
    return e;
}

Result<std::vector<PlaneReport>> parseOpenSkyStates(const QByteArray &json)
{
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return fail(tr("OpenSky: invalid JSON (%1)").arg(err.errorString()));
    const QJsonObject root = doc.object();
    const auto now = std::chrono::system_clock::time_point{
        std::chrono::seconds{static_cast<std::int64_t>(root.value(QLatin1StringView("time")).toDouble())}};
    std::vector<PlaneReport> out;
    const QJsonArray states = root.value(QLatin1StringView("states")).toArray(); // null: no planes
    out.reserve(static_cast<std::size_t>(states.size()));
    for (const auto &v : states) {
        const QJsonArray s = v.toArray();
        if (s.size() < 17)
            continue;
        const auto lon = num(s, 5);
        const auto lat = num(s, 6);
        const auto speed = num(s, 9);
        const auto track = num(s, 10);
        const bool on_ground = s.at(8).toBool();
        // barometric, else geometric; planes on the ground often have neither
        auto alt = num(s, 7) ? num(s, 7) : num(s, 13);
        if (!alt && on_ground)
            alt = 0.0;
        if (!lon || !lat || !speed || !track || !alt)
            continue;
        PlaneReport r;
        r.on_ground = on_ground;
        r.plane.hex = s.at(0).toString().trimmed().toUpper().toStdString();
        r.plane.call = s.at(1).toString().trimmed().toUpper().toStdString();
        const auto t = num(s, 3);
        r.plane.time =
            t ? std::chrono::system_clock::time_point{std::chrono::seconds{std::llround(*t)}} : now;
        r.plane.position = {.lat_deg = *lat, .lon_deg = *lon};
        r.plane.alt_m = *alt;
        r.plane.speed_mps = *speed;
        r.plane.track_deg = *track;
        r.plane.vspeed_mps = num(s, 11);
        if (s.size() > 17)
            r.plane.category = category(s.at(17).toInt());
        out.push_back(std::move(r));
    }
    return out;
}

OpenSkyFeed::OpenSkyFeed(QString client_id, QString client_secret, Endpoints endpoints, double radius_km)
    : m_client_id(std::move(client_id)), m_client_secret(std::move(client_secret)),
      m_endpoints(std::move(endpoints)), m_radius_km(radius_km)
{}

QString OpenSkyFeed::name() const
{
    return QStringLiteral("OpenSky");
}

QString OpenSkyFeed::version() const
{
    return QStringLiteral("1");
}

QString OpenSkyFeed::info() const
{
    return tr("Planes from the OpenSky Network (https://opensky-network.org), with your own API client "
              "(client ID and secret from your OpenSky account page). JetSked asks for the area around "
              "your station at most every 90 seconds; the radius and the interval are in the options.");
}

QString OpenSkyFeed::disclaimer() const
{
    return tr("The OpenSky Network allows the use of its data for non-profit research and education only, "
              "under its terms of use: https://opensky-network.org/about/terms-of-use\n\n"
              "Data source: The OpenSky Network, https://opensky-network.org\n\n"
              "JetSked logs in with your API client and asks for the planes around your station at most "
              "every 90 seconds, within the daily credits of an OpenSky account. OpenSky sees your account "
              "and the area you ask about.");
}

QJsonObject OpenSkyFeed::settings() const
{
    return {{QStringLiteral("client_id"), m_client_id}}; // never the secret
}

void OpenSkyFeed::setSettings(const QJsonObject &settings)
{
    m_client_id = settings.value(QLatin1StringView("client_id")).toString();
    m_token.clear();
}

Result<QByteArray> OpenSkyFeed::token(const std::stop_token &stop)
{
    const auto now = std::chrono::steady_clock::now();
    if (!m_token.isEmpty() && now < m_token_expires)
        return m_token;
    if (m_client_id.isEmpty() || m_client_secret.isEmpty())
        return fail(tr("OpenSky: set your client ID and secret under Settings ▸ Options ▸ Plane feeds"));
    const QByteArray form = "grant_type=client_credentials&client_id=" + formValue(m_client_id) +
                            "&client_secret=" + formValue(m_client_secret);
    auto r = httpPost(m_endpoints.token, form, "application/x-www-form-urlencoded", stop);
    if (!r)
        return std::unexpected(r.error());
    if (r->status == 400 || r->status == 401)
        return fail(tr("OpenSky rejected the login: check the client ID and secret"));
    if (r->status != 200)
        return fail(tr("OpenSky login: HTTP status %1").arg(r->status));
    const QJsonObject o = QJsonDocument::fromJson(r->body).object();
    const QByteArray t = o.value(QLatin1StringView("access_token")).toString().toUtf8();
    if (t.isEmpty())
        return fail(tr("OpenSky login: no access token in the answer"));
    // renew a minute early (tokens last 30 minutes)
    const int lifetime = std::max(60, o.value(QLatin1StringView("expires_in")).toInt(1800));
    m_token = t;
    m_token_expires = now + std::chrono::seconds{lifetime - 60};
    return m_token;
}

Result<PollResult> OpenSkyFeed::poll(const FeedArgs &args, const std::stop_token &stop)
{
    auto t = token(stop);
    if (!t)
        return std::unexpected(t.error());
    QUrlQuery q;
    const auto &a = args.area;
    const bool across = a.min_lon_deg > a.max_lon_deg; // OpenSky boxes cannot cross 180°
    q.addQueryItem(QStringLiteral("lamin"), QString::number(a.min_lat_deg, 'f', 4));
    q.addQueryItem(QStringLiteral("lomin"), QString::number(across ? -180.0 : a.min_lon_deg, 'f', 4));
    q.addQueryItem(QStringLiteral("lamax"), QString::number(a.max_lat_deg, 'f', 4));
    q.addQueryItem(QStringLiteral("lomax"), QString::number(across ? 180.0 : a.max_lon_deg, 'f', 4));
    q.addQueryItem(QStringLiteral("extended"), QStringLiteral("1"));
    QUrl url = m_endpoints.api.resolved(QUrl(QStringLiteral("states/all")));
    url.setQuery(q);
    auto r = httpGet(url, stop, {}, {{"Authorization", "Bearer " + *t}});
    if (!r)
        return std::unexpected(r.error());
    if (r->status == 401) {
        m_token.clear(); // expired early: log in again next time
        return fail(tr("OpenSky: the login has expired; trying again"));
    }
    if (r->status == 429 || r->status == 503) {
        // out of credits for today, or busy
        return PollResult{.reports = {}, .retry_after = r->retry_after.value_or(std::chrono::seconds{600})};
    }
    if (r->status != 200)
        return fail(tr("OpenSky: HTTP status %1").arg(r->status));
    auto reports = parseOpenSkyStates(r->body);
    if (!reports)
        return std::unexpected(reports.error());
    if (m_radius_km > 0.0 && geo::isValid(args.my))
        std::erase_if(*reports, [&](const PlaneReport &p) {
            return geo::distanceKm(args.my, p.plane.position) > m_radius_km;
        });
    return PollResult{.reports = std::move(*reports), .retry_after = std::nullopt};
}

} // namespace jetsked::planefeeds
