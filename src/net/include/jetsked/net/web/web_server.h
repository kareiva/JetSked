// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The built-in web server: the static web UI from a wwwroot directory and
// upstream's JSON endpoints (/planes.json, /location.json, ...), with the
// same paths, query parameters and JSON shapes. Port of
// AirScout/Webserver.cs (HttpListener + WebserverDeliver) onto QHttpServer.
//
// Differences from upstream (docs/upstream-deviations.md):
// - binds to Settings::web_address, 127.0.0.1 by default (D4);
// - /settings.json and /planefeedsettings.json blank every secret (D6);
// - D40–D43: robustness and the endpoints JetSked builds itself.
//
// Threading: the server, its databases and its NearestService live in the
// thread that calls start(), and every request is answered there. Run it in
// a worker thread (or the CLI's main thread), never the GUI thread.

#include "jetsked/aircraft/aircraft_db.h"
#include "jetsked/core/band.h"
#include "jetsked/core/result.h"
#include "jetsked/net/nearest_service.h"

#include <QJsonObject>
#include <QString>
#include <QtGlobal>

#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

namespace jetsked::net {

/// One configured plane feed, as upstream's Planes_PlaneFeed1..3.
struct WebPlaneFeed {
    QString name;         ///< IPlaneFeed::name()
    QJsonObject settings; ///< IPlaneFeed::settings(); secrets are blanked before serving
};

class WebServer {
public:
    struct Config {
        /// Stations, paths, planes and the elevation model. Its settings
        /// supply web_address, web_port and best_case_elevation.
        NearestService::Config service;
        /// Static files (share/jetsked/wwwroot). Empty: JSON endpoints only.
        std::filesystem::path wwwroot;
        /// Upstream's Properties.Settings.Default.Band: used when a request
        /// has no BAND parameter.
        Band default_band = Band::B144M;
        /// The configured feeds, in order (at most three are listed, as
        /// upstream). Called on the server thread for every request of
        /// /planefeedsettings.json and /settings.json; unset: no feeds.
        std::function<std::vector<WebPlaneFeed>()> plane_feeds;
        /// The airports for /airports.json. Unset: read from
        /// <data_dir>/aircraft.db3 (read-only) if it exists, else none.
        std::function<std::vector<aircraft::Airport>()> airports;
    };

    explicit WebServer(Config config);
    ~WebServer();
    WebServer(const WebServer &) = delete;
    WebServer &operator=(const WebServer &) = delete;
    WebServer(WebServer &&) = delete;
    WebServer &operator=(WebServer &&) = delete;

    /// Listen on web_address:web_port (port 0: any free port). Returns the
    /// port in use. Fails if the address is invalid or the port is taken.
    [[nodiscard]] Result<quint16> start();
    /// Close the listening socket; open connections are dropped.
    void stop();

    [[nodiscard]] bool isListening() const;
    /// The listening port, or 0 when stopped.
    [[nodiscard]] quint16 port() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace jetsked::net
