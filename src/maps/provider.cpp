// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/maps/provider.h"

#include "jetsked/version.h"

#include <QUrl>

#include <algorithm>

namespace jetsked::maps {

const std::vector<TileProvider> &builtinProviders()
{
    static const std::vector<TileProvider> providers{
        TileProvider{.id = ProviderId::Osm,
                     .key = QStringLiteral("osm"),
                     .name = QStringLiteral("OpenStreetMap"),
                     .url_template = QStringLiteral("https://tile.openstreetmap.org/{z}/{x}/{y}.png"),
                     .subdomains = {},
                     .max_zoom = 19,
                     .needs_api_key = false,
                     .attribution = QStringLiteral("© OpenStreetMap contributors"),
                     .attribution_url = QStringLiteral("https://www.openstreetmap.org/copyright"),
                     .viewport_only = true},
        TileProvider{.id = ProviderId::OpenTopoMap,
                     .key = QStringLiteral("opentopomap"),
                     .name = QStringLiteral("OpenTopoMap"),
                     .url_template = QStringLiteral("https://{s}.tile.opentopomap.org/{z}/{x}/{y}.png"),
                     .subdomains = QStringLiteral("abc"),
                     .max_zoom = 17,
                     .needs_api_key = false,
                     .attribution = QStringLiteral("Map data: © OpenStreetMap contributors, SRTM | "
                                                   "Map style: © OpenTopoMap (CC-BY-SA)"),
                     .attribution_url = QStringLiteral("https://opentopomap.org/about"),
                     .viewport_only = true},
        TileProvider{
            .id = ProviderId::ThunderforestLandscape,
            .key = QStringLiteral("thunderforest-landscape"),
            .name = QStringLiteral("Thunderforest Landscape"),
            .url_template =
                QStringLiteral("https://tile.thunderforest.com/landscape/{z}/{x}/{y}.png?apikey={apikey}"),
            .subdomains = {},
            .max_zoom = 19,
            .needs_api_key = true,
            .attribution = QStringLiteral("Maps © www.thunderforest.com, Data © www.osm.org/copyright"),
            .attribution_url = QStringLiteral("https://www.thunderforest.com/"),
            .viewport_only = true},
        TileProvider{
            .id = ProviderId::ThunderforestOutdoors,
            .key = QStringLiteral("thunderforest-outdoors"),
            .name = QStringLiteral("Thunderforest Outdoors"),
            .url_template =
                QStringLiteral("https://tile.thunderforest.com/outdoors/{z}/{x}/{y}.png?apikey={apikey}"),
            .subdomains = {},
            .max_zoom = 19,
            .needs_api_key = true,
            .attribution = QStringLiteral("Maps © www.thunderforest.com, Data © www.osm.org/copyright"),
            .attribution_url = QStringLiteral("https://www.thunderforest.com/"),
            .viewport_only = true},
    };
    return providers;
}

std::optional<TileProvider> providerByKey(const QString &key)
{
    for (const auto &p : builtinProviders())
        if (p.key == key)
            return p;
    return std::nullopt;
}

std::optional<TileProvider> customProvider(const QString &url_template, const QString &attribution,
                                           int max_zoom)
{
    const QUrl url(QString(url_template).replace(u'{', u'_').replace(u'}', u'_'));
    if (!url_template.contains(u"{z}") || !url_template.contains(u"{x}") || !url_template.contains(u"{y}") ||
        !url.isValid() || (url.scheme() != u"https" && url.scheme() != u"http") || url.host().isEmpty())
        return std::nullopt;
    return TileProvider{.id = ProviderId::Custom,
                        .key = QStringLiteral("custom"),
                        .name = QStringLiteral("Custom"),
                        .url_template = url_template,
                        .subdomains = QStringLiteral("abc"),
                        .max_zoom = std::clamp(max_zoom, 0, 19),
                        .needs_api_key = url_template.contains(u"{apikey}"),
                        .attribution = attribution,
                        .attribution_url = {},
                        .viewport_only = true};
}

QString tileUrl(const TileProvider &p, int zoom, int x, int y, const QString &api_key)
{
    QString url = p.url_template;
    url.replace(QStringLiteral("{z}"), QString::number(zoom));
    url.replace(QStringLiteral("{x}"), QString::number(x));
    url.replace(QStringLiteral("{y}"), QString::number(y));
    if (!p.subdomains.isEmpty())
        url.replace(QStringLiteral("{s}"), QString(p.subdomains.at((x + y) % p.subdomains.size())));
    url.replace(QStringLiteral("{apikey}"), QString::fromLatin1(QUrl::toPercentEncoding(api_key)));
    return url;
}

QByteArray tileUserAgent()
{
    return QByteArrayLiteral("JetSked/") +
           QByteArray(kVersion.data(), static_cast<qsizetype>(kVersion.size())) +
           QByteArrayLiteral(" (+https://github.com/kareiva/JetSked)");
}

} // namespace jetsked::maps
