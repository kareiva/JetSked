// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Polls one feed on its own thread, validates the reports and stores them
// in the plane cache. Honours the feed's minimum interval and Retry-After,
// and refuses to start a feed whose disclaimer was not accepted.

#include "jetsked/aircraft/plane_cache.h"
#include "jetsked/planefeeds/iplanefeed.h"

#include <QString>

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

namespace jetsked::planefeeds {

struct FeedStatus {
    std::size_t received = 0; ///< reports in the last poll
    std::size_t accepted = 0; ///< valid, airborne and inside the altitude band
    std::size_t updated = 0;  ///< newer than what the cache held
    QString error;            ///< empty on success
    std::chrono::seconds next_poll{0};
};

/// Validate reports: drop ground traffic, failed aircraft::check and
/// altitudes outside [min_alt, max_alt]; normalise hex and callsign.
[[nodiscard]] std::vector<PlaneInfo> acceptReports(const std::vector<PlaneReport> &reports,
                                                   const FeedArgs &args);

class FeedRunner {
public:
    using StatusFn = std::function<void(const FeedStatus &)>;

    FeedRunner(std::unique_ptr<IPlaneFeed> feed, aircraft::PlaneCache &cache);
    FeedRunner(const FeedRunner &) = delete;
    FeedRunner &operator=(const FeedRunner &) = delete;
    FeedRunner(FeedRunner &&) = delete;
    FeedRunner &operator=(FeedRunner &&) = delete;
    ~FeedRunner(); ///< stops and joins

    /// Start polling every \p interval (raised to the feed's minimum).
    /// Fails if the feed has a disclaimer and \p disclaimer_accepted is false.
    [[nodiscard]] Result<void> start(const FeedArgs &args, std::chrono::seconds interval,
                                     bool disclaimer_accepted, StatusFn on_status = {});
    void stop();

    /// One poll on the calling thread (also used by the worker).
    FeedStatus pollOnce(const FeedArgs &args, const std::stop_token &stop = {});

    [[nodiscard]] const IPlaneFeed &feed() const noexcept { return *m_feed; }

private:
    std::unique_ptr<IPlaneFeed> m_feed;
    aircraft::PlaneCache &m_cache;
    std::jthread m_thread;
};

} // namespace jetsked::planefeeds
