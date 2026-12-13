// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// The OpenSky Network REST API (https://openskynetwork.github.io/opensky-api/rest.html):
// state vectors in a bounding box, with an OAuth2 client-credentials token
// (basic auth is discontinued; docs/plane-feeds.md). Opt-in only: OpenSky
// allows non-profit research and education use, shown as the feed's terms.
// A registered account has 4000 credits a day and a box of 100–400 square
// degrees costs 3, so the feed polls at most every 90 s.

#include "jetsked/planefeeds/iplanefeed.h"

#include <QString>
#include <QUrl>

#include <chrono>
#include <optional>

namespace jetsked::planefeeds {

/// Parse a states/all response: state vectors (icao24, callsign, …) in SI
/// units already. Planes without position, track or speed are skipped.
[[nodiscard]] Result<std::vector<PlaneReport>> parseOpenSkyStates(const QByteArray &json);

/// Where OpenSky's login and API are (tests use a mock server).
struct OpenSkyEndpoints {
    QUrl token = QUrl(QStringLiteral(
        "https://auth.opensky-network.org/auth/realms/opensky-network/protocol/openid-connect/token"));
    QUrl api = QUrl(QStringLiteral("https://opensky-network.org/api/"));
};

class OpenSkyFeed final : public IPlaneFeed {
public:
    using Endpoints = OpenSkyEndpoints;

    /// \p client_secret comes from the keyring; it is never logged.
    OpenSkyFeed(QString client_id, QString client_secret, Endpoints endpoints = {});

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
    QByteArray m_token;
    std::chrono::steady_clock::time_point m_token_expires;
};

} // namespace jetsked::planefeeds
