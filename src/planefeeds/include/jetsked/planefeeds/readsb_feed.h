// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The user's own receiver: readsb, dump1090 (FlightAware, mutability) or
// tar1090 "aircraft.json". Format: https://github.com/wiedehopf/readsb/blob/dev/README-json.md
// and https://github.com/flightaware/dump1090/blob/master/README-json.md.
// Port of the role of AirScout.PlaneFeeds.Plugin.DUMP1090/VRS-style local
// plugins; JSON parsing written for the documented format.

#include "jetsked/planefeeds/iplanefeed.h"

#include <QByteArray>
#include <QUrl>

namespace jetsked::planefeeds {

/// Parse an aircraft.json document (or the same records under "ac", as the
/// readsb API and adsb.lol v2 return them, with "now" in milliseconds). Units are converted to SI; positions
/// older than \p max_position_age are skipped; aircraft without a position,
/// track or ground speed are skipped (upstream rejected them in Check);
/// non-ICAO addresses ("~...") are skipped. Report times come from "now"
/// minus "seen_pos" (falling back to \p fallback_now).
[[nodiscard]] Result<std::vector<PlaneReport>>
parseAircraftJson(const QByteArray &json, std::chrono::system_clock::time_point fallback_now,
                  std::chrono::seconds max_position_age = std::chrono::seconds{60});

class ReadsbFeed final : public IPlaneFeed {
public:
    /// \p url: the receiver's base URL ("http://host/dump1090",
    /// "http://host:8080", "http://host/tar1090") or the aircraft.json URL.
    explicit ReadsbFeed(QUrl url = {});

    [[nodiscard]] QString name() const override;
    [[nodiscard]] QString version() const override;
    [[nodiscard]] QString info() const override;
    [[nodiscard]] QString disclaimer() const override;
    [[nodiscard]] bool hasSettings() const override { return true; }
    [[nodiscard]] QJsonObject settings() const override;
    void setSettings(const QJsonObject &settings) override;
    [[nodiscard]] std::chrono::seconds minimumInterval() const override { return std::chrono::seconds{1}; }
    [[nodiscard]] Result<PollResult> poll(const FeedArgs &args, const std::stop_token &stop) override;

    /// The aircraft.json URL that \p url resolves to.
    [[nodiscard]] static QUrl aircraftJsonUrl(const QUrl &url);

private:
    QUrl m_url;
};

} // namespace jetsked::planefeeds
