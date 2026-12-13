// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The plane-feed interface (AGENTS.md §4.4). Port of the contract in
// AirScout.PlaneFeeds.Plugin/IPlaneFeedPlugin.cs, as compiled-in modules.
//
// A feed converts its wire format to SI units (PlaneInfo) and reports the
// ground flag; validation against aircraft::check happens in FeedRunner.

#include "jetsked/core/geo.h"
#include "jetsked/core/plane.h"
#include "jetsked/core/result.h"

#include <QJsonObject>
#include <QString>

#include <chrono>
#include <optional>
#include <stop_token>
#include <vector>

namespace jetsked::planefeeds {

/// One plane as a feed reported it. Port of PlaneFeedPluginPlaneInfo.
struct PlaneReport {
    PlaneInfo plane;
    bool on_ground = false; ///< ground traffic is never used (VersionHistory 1.4.2.0)
};

/// What a feed should cover. Port of PlaneFeedPluginArgs (the fields feeds use).
struct FeedArgs {
    geo::GeoRect area;      ///< MinLat/MinLon/MaxLat/MaxLon
    geo::GeoPoint my;       ///< MyLat/MyLon
    double min_alt_m = 0.0; ///< reports below are dropped
    double max_alt_m = 15'240.0;
};

struct PollResult {
    std::vector<PlaneReport> reports;
    /// Set when the server asked us to slow down (HTTP 429 / Retry-After).
    std::optional<std::chrono::seconds> retry_after;
};

class IPlaneFeed {
public:
    IPlaneFeed() = default;
    IPlaneFeed(const IPlaneFeed &) = delete;
    IPlaneFeed &operator=(const IPlaneFeed &) = delete;
    IPlaneFeed(IPlaneFeed &&) = delete;
    IPlaneFeed &operator=(IPlaneFeed &&) = delete;
    virtual ~IPlaneFeed() = default;

    [[nodiscard]] virtual QString name() const = 0;
    [[nodiscard]] virtual QString version() const = 0;
    [[nodiscard]] virtual QString info() const = 0;
    /// Terms the user must accept before first use; empty if none (e.g. the
    /// user's own receiver). Port of IPlaneFeedPlugin.Disclaimer.
    [[nodiscard]] virtual QString disclaimer() const = 0;

    [[nodiscard]] virtual bool hasSettings() const = 0;
    [[nodiscard]] virtual QJsonObject settings() const = 0;
    virtual void setSettings(const QJsonObject &settings) = 0;

    /// The shortest time between polls the feed's terms allow.
    [[nodiscard]] virtual std::chrono::seconds minimumInterval() const = 0;

    virtual void start(const FeedArgs & /*args*/) {}
    /// Fetch the current planes. Runs off the GUI thread; must return
    /// promptly when \p stop is requested.
    [[nodiscard]] virtual Result<PollResult> poll(const FeedArgs &args, const std::stop_token &stop) = 0;
    virtual void stop() {}
};

} // namespace jetsked::planefeeds
