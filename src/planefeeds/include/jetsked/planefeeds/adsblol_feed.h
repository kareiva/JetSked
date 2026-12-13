// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// adsb.lol: a community ADS-B network with a public REST API
// (https://api.adsb.lol/api/openapi.json). Its data is licensed ODbL 1.0, so
// the terms are shown before first use and adsb.lol is credited in the UI.
// Without an API key the API allows 500 requests a day per IP address
// (docs/plane-feeds.md), so this feed polls at most every 3 minutes.

#include "jetsked/planefeeds/iplanefeed.h"

#include <QUrl>

namespace jetsked::planefeeds {

class AdsbLolFeed final : public IPlaneFeed {
public:
    static constexpr double kMaxRadiusNm = 250.0; ///< the API's limit

    /// \p api_base: "https://api.adsb.lol" (tests pass a mock server).
    explicit AdsbLolFeed(QUrl api_base = QUrl(QStringLiteral("https://api.adsb.lol")));

    [[nodiscard]] QString name() const override;
    [[nodiscard]] QString version() const override;
    [[nodiscard]] QString info() const override;
    [[nodiscard]] QString disclaimer() const override;
    [[nodiscard]] bool hasSettings() const override { return false; }
    [[nodiscard]] QJsonObject settings() const override { return {}; }
    void setSettings(const QJsonObject & /*settings*/) override {}
    [[nodiscard]] std::chrono::seconds minimumInterval() const override { return std::chrono::seconds{180}; }
    [[nodiscard]] Result<PollResult> poll(const FeedArgs &args, const std::stop_token &stop) override;

    /// The request for \p args: a circle around the area's centre (or the
    /// station) that covers the area, capped at 250 NM.
    [[nodiscard]] QUrl pointUrl(const FeedArgs &args) const;

private:
    QUrl m_base;
};

} // namespace jetsked::planefeeds
