// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The JSON endpoints of the built-in web server, independent of HTTP.
// Port of the Deliver* functions of AirScout/Webserver.cs. Internal to
// jetsked_net.

#include "jetsked/elevation/elevation_path.h"
#include "jetsked/net/nearest_service.h"
#include "jetsked/net/web/web_server.h"
#include "jetsked/stations/station_db.h"
#include "jetsked/stations/station_site.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QUrl>

#include <chrono>
#include <optional>
#include <string>

namespace jetsked::net::web {

/// What an endpoint answers. Upstream answered every request with 200, also
/// for errors, whose body is plain text starting with "Error:".
struct Reply {
    int status = 200;
    QByteArray mime;
    QByteArray body;
};

/// Upstream's content type for every JSON endpoint.
inline constexpr QByteArrayView kJsonMime{"text/json"};

/// Query parameters with upper-case keys and values, as upstream
/// (paramstr.ToUpper() before HttpUtility.ParseQueryString). '+' is a space;
/// repeated keys are joined with ',' (NameValueCollection.Get).
using Query = QHash<QString, QString>;
[[nodiscard]] Query parseQuery(const QUrl &url);

/// A secret, by its key: passwords, API keys, tokens, client ids and
/// secrets, user names and upstream's instance/device ids (deviation D6).
[[nodiscard]] bool isSecretKey(const QString &key);
/// \p value with every secret blanked: strings become "", other values the
/// empty value of their type; credentials and secret query items inside
/// URL strings are removed too. The shape stays the same.
[[nodiscard]] QJsonValue scrubSecrets(const QJsonValue &value);

/// ISO 8601 UTC as Newtonsoft.Json wrote DateTime: seconds, then up to 7
/// fraction digits without trailing zeros, then "Z".
[[nodiscard]] QString isoTime(std::chrono::system_clock::time_point t);

/// Upstream's settings with their defaults (settings_template.cpp).
[[nodiscard]] QByteArrayView upstreamSettingsTemplate() noexcept;

class Endpoints {
public:
    /// \p config must outlive the endpoints.
    explicit Endpoints(const WebServer::Config &config);
    ~Endpoints();
    Endpoints(const Endpoints &) = delete;
    Endpoints &operator=(const Endpoints &) = delete;
    Endpoints(Endpoints &&) = delete;
    Endpoints &operator=(Endpoints &&) = delete;

    /// The reply for \p path (any letter case, without the query), or
    /// nullopt if it is not an endpoint.
    [[nodiscard]] std::optional<Reply> handle(const QString &path, const Query &query);

    // The endpoints, by upstream's Deliver* name.
    [[nodiscard]] Reply planes();
    [[nodiscard]] Reply aircraftList();
    [[nodiscard]] Reply version() const;
    [[nodiscard]] Reply settings() const;
    [[nodiscard]] Reply bands() const;
    [[nodiscard]] Reply bandValues() const;
    [[nodiscard]] Reply aircraftCategories() const;
    [[nodiscard]] Reply location(const Query &q);
    [[nodiscard]] Reply qrv(const Query &q);
    [[nodiscard]] Reply elevationPath(const Query &q);
    [[nodiscard]] Reply propagationPath(const Query &q);
    [[nodiscard]] Reply nearestPlanes(const Query &q);
    [[nodiscard]] Reply airports() const;
    [[nodiscard]] Reply planeFeedSettings() const;

private:
    [[nodiscard]] const stations::StationDatabase *stationDb();
    [[nodiscard]] double stepWidthM() const;
    /// Port of WebserverDeliver.LocationFind: the stored location (the most
    /// recent one if \p loc is empty), or the locator's centre; with
    /// elevation and, if \p best_case, the best-case position.
    [[nodiscard]] std::optional<stations::StationSite> locationFind(const std::string &call,
                                                                    const std::string &loc, bool best_case);
    /// QRVFindOrCreateDefault plus the "set defaults if zero" lines.
    [[nodiscard]] stations::Qrv qrvFor(const std::string &call, const std::string &loc, Band band);
    [[nodiscard]] QString dataDir() const;

    const WebServer::Config &m_config;
    elevation::ElevationFn m_elevation;
    NearestService m_service;
    bool m_stations_opened = false;
    std::optional<stations::StationDatabase> m_stations;
};

} // namespace jetsked::net::web
