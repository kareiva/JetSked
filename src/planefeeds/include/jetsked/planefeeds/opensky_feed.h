// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// The OpenSky Network REST API (https://openskynetwork.github.io/opensky-api/rest.html):
// state vectors in a bounding box, with an OAuth2 client-credentials token
// (basic auth is discontinued; docs/plane-feeds.md). Opt-in only: OpenSky
// allows non-profit research and education use, shown as the feed's terms.
// A registered account has 4000 credits a day and a box costs 1–4 credits
// by its size, so the feed polls at most every 90 s; the user picks the
// radius and the interval (Settings::opensky_radius_km / opensky_interval_s).

#include "jetsked/planefeeds/iplanefeed.h"

#include <QString>
#include <QUrl>

#include <chrono>
#include <optional>

namespace jetsked::planefeeds {

/// Parse a states/all response: state vectors (icao24, callsign, …) in SI
/// units already. Planes without position, track or speed are skipped.
[[nodiscard]] Result<std::vector<PlaneReport>> parseOpenSkyStates(const QByteArray &json);

/// Credits a registered OpenSky account gets per day.
inline constexpr int kOpenSkyDailyCredits = 4000;

/// The size of the box OpenSky is asked for [square degrees]. A box across
/// 180° is asked for as the whole band of longitudes, as poll() does.
[[nodiscard]] double openSkyAreaSqDeg(const geo::GeoRect &box) noexcept;

/// Credits one states/all request for \p box costs: 1 up to 25 square
/// degrees, 2 up to 100, 3 up to 400, 4 above (OpenSky REST API docs).
[[nodiscard]] int openSkyCreditsPerRequest(const geo::GeoRect &box) noexcept;

/// What polling \p box every \p interval costs a day.
struct OpenSkyEstimate {
    double area_sq_deg = 0.0;
    int credits_per_request = 0;
    int requests_per_day = 0;
    int credits_per_day = 0;
    /// More than kOpenSkyDailyCredits: OpenSky stops answering for the rest of the day.
    bool over_quota = false;
    /// More than 90 % of kOpenSkyDailyCredits: little is left for restarts
    /// (each polls at once) or other use of the same account. With the
    /// shortest interval (90 s) only this one can happen: 960 × 4 = 3840.
    bool near_quota = false;
};
[[nodiscard]] OpenSkyEstimate openSkyDailyEstimate(const geo::GeoRect &box,
                                                   std::chrono::seconds interval) noexcept;

/// Where OpenSky's login and API are (tests use a mock server).
struct OpenSkyEndpoints {
    QUrl token = QUrl(QStringLiteral(
        "https://auth.opensky-network.org/auth/realms/opensky-network/protocol/openid-connect/token"));
    QUrl api = QUrl(QStringLiteral("https://opensky-network.org/api/"));
};

class OpenSkyFeed final : public IPlaneFeed {
public:
    using Endpoints = OpenSkyEndpoints;

    /// \p client_secret comes from the keyring; it is never logged. With
    /// \p radius_km > 0, planes farther than that from FeedArgs::my are dropped
    /// (the corners of the box are outside the circle).
    OpenSkyFeed(QString client_id, QString client_secret, Endpoints endpoints = {}, double radius_km = 0.0);

    [[nodiscard]] QString name() const override;
    [[nodiscard]] QString version() const override;
    [[nodiscard]] QString info() const override;
    [[nodiscard]] QString disclaimer() const override;
    [[nodiscard]] bool hasSettings() const override { return true; }
    [[nodiscard]] QJsonObject settings() const override;
    void setSettings(const QJsonObject &settings) override;
    [[nodiscard]] std::chrono::seconds minimumInterval() const override { return std::chrono::seconds{90}; }
    [[nodiscard]] Result<PollResult> poll(const FeedArgs &args, const std::stop_token &stop) override;

private:
    Result<QByteArray> token(const std::stop_token &stop);

    QString m_client_id;
    QString m_client_secret;
    Endpoints m_endpoints;
    double m_radius_km = 0.0;
    QByteArray m_token;
    std::chrono::steady_clock::time_point m_token_expires;
};

} // namespace jetsked::planefeeds
