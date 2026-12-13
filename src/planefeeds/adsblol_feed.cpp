// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/planefeeds/adsblol_feed.h"

#include "jetsked/core/geo.h"
#include "jetsked/planefeeds/http_get.h"
#include "jetsked/planefeeds/readsb_feed.h"

#include <QCoreApplication>

#include <algorithm>
#include <array>

namespace jetsked::planefeeds {

namespace {

constexpr double kKmPerNm = 1.852;
constexpr double kMinRadiusNm = 25.0;

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::planefeeds", text);
}

bool isEmpty(const geo::GeoRect &r)
{
    return r.min_lat_deg == r.max_lat_deg && r.min_lon_deg == r.max_lon_deg;
}

} // namespace

AdsbLolFeed::AdsbLolFeed(QUrl api_base) : m_base(std::move(api_base)) {}

QString AdsbLolFeed::name() const
{
    return QStringLiteral("adsb.lol");
}

QString AdsbLolFeed::version() const
{
    return QStringLiteral("2");
}

QString AdsbLolFeed::info() const
{
    return tr("Planes from adsb.lol, a community network of ADS-B receivers (https://adsb.lol). "
              "Without an API key it allows 500 requests a day, so JetSked asks every 3 minutes.");
}

QString AdsbLolFeed::disclaimer() const
{
    return tr("adsb.lol data is made available under the Open Database License (ODbL 1.0): "
              "https://www.adsb.lol/docs/privacy-license\n\n"
              "JetSked shows it with the credit \"adsb.lol (ODbL)\". JetSked asks for the planes around your "
              "station at most every 3 minutes, within adsb.lol's limit of 500 requests a day per address. "
              "adsb.lol sees your IP address and the area you ask about.");
}

QUrl AdsbLolFeed::pointUrl(const FeedArgs &args) const
{
    geo::GeoPoint centre = args.my;
    double radius_nm = kMaxRadiusNm;
    if (!isEmpty(args.area)) {
        const auto &a = args.area;
        double lon = (a.min_lon_deg + a.max_lon_deg) / 2.0;
        if (a.min_lon_deg > a.max_lon_deg) // across the antimeridian
            lon = lon > 0.0 ? lon - 180.0 : lon + 180.0;
        centre = {.lat_deg = (a.min_lat_deg + a.max_lat_deg) / 2.0, .lon_deg = lon};
        const std::array<geo::GeoPoint, 4> corners{{{.lat_deg = a.min_lat_deg, .lon_deg = a.min_lon_deg},
                                                    {.lat_deg = a.min_lat_deg, .lon_deg = a.max_lon_deg},
                                                    {.lat_deg = a.max_lat_deg, .lon_deg = a.min_lon_deg},
                                                    {.lat_deg = a.max_lat_deg, .lon_deg = a.max_lon_deg}}};
        double far_km = 0.0;
        for (const auto &c : corners)
            far_km = std::max(far_km, geo::distanceKm(centre, c));
        radius_nm = std::clamp(far_km / kKmPerNm, kMinRadiusNm, kMaxRadiusNm);
    }
    return m_base.resolved(QUrl(QStringLiteral("v2/point/%1/%2/%3")
                                    .arg(centre.lat_deg, 0, 'f', 4)
                                    .arg(centre.lon_deg, 0, 'f', 4)
                                    .arg(static_cast<int>(radius_nm))));
}

Result<PollResult> AdsbLolFeed::poll(const FeedArgs &args, const std::stop_token &stop)
{
    const QUrl url = pointUrl(args);
    auto r = httpGet(url, stop);
    if (!r)
        return std::unexpected(r.error());
    if (r->status == 429 || r->status == 503)
        return PollResult{.reports = {}, .retry_after = r->retry_after.value_or(minimumInterval())};
    if (r->status != 200)
        return fail(tr("adsb.lol: HTTP status %1").arg(r->status));
    auto reports = parseAircraftJson(r->body, std::chrono::system_clock::now());
    if (!reports)
        return std::unexpected(reports.error());
    return PollResult{.reports = std::move(*reports), .retry_after = std::nullopt};
}

} // namespace jetsked::planefeeds
