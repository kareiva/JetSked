// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// What the server does with each Win-Test message addressed to it. Port of
// the dispatch logic in AirScout/MapDlg.cs (~7005–7590: bw_WinTestReceive,
// DispatchWinTestMsg, ASShowPath, ASSetPath, ASWatchlist, ASAddWatch,
// ASRemoveWatch), moved out of the window so it can be tested without UDP.
//
// The dispatcher only parses, checks and formats. The calculation
// (ASSETPATH) and the app state (path shown, watch list) sit behind Handler.
//
// Deviations (docs/upstream-deviations.md D32):
// - 4-character locators are accepted (upstream's Substring(0, 6) threw, so
//   no reply was sent); longer ones are cut to 6 characters as upstream.
// - ASSHOWPATH maps any frequency inside a band (qrg / 10000, as ASSETPATH
//   does), not only the exact band-start strings.
// - A plane without a callsign (D9) is listed by its hex address.

#include "jetsked/aircraft/nearest_planes.h"
#include "jetsked/core/result.h"
#include "jetsked/net/nearest_service.h"
#include "jetsked/net/wintest/message.h"

#include <chrono>
#include <optional>
#include <string>
#include <vector>

namespace jetsked::net::wintest {

/// One plane in an ASNEAREST reply.
struct NearestEntry {
    std::string call;
    char category = 'N'; ///< planecategory::shortLabel
    int qrb_km = 0;      ///< distance to the crossing, truncated as upstream
    int potential = 0;
    int minutes = 0;
    bool operator==(const NearestEntry &) const = default;
};

/// The planes upstream listed: a crossing and potential > 0, in order.
[[nodiscard]] std::vector<NearestEntry> nearestEntries(const std::vector<aircraft::NearestPlane> &planes);

struct WatchItem {
    std::string call;
    std::string loc;      ///< empty in ASADDWATCH: the handler looks it up
    bool checked = false; ///< ASADDWATCH's flag; ASWATCHLIST sends none
    bool operator==(const WatchItem &) const = default;
};

class Handler {
public:
    virtual ~Handler() = default;
    /// ASSETPATH: the planes for the path. An error means no reply (upstream
    /// logged and sent nothing).
    [[nodiscard]] virtual Result<std::vector<NearestEntry>> setPath(const PathQuery &query) = 0;
    /// ASSHOWPATH: show this path. Band None: keep the current band.
    virtual void showPath(const PathQuery &query) { (void)query; }
    /// ASWATCHLIST (only with sync from KST): the complete list.
    virtual void replaceWatchlist(const std::vector<WatchItem> &items) { (void)items; }
    /// ASADDWATCH (only without sync from KST).
    virtual void addWatch(const std::vector<WatchItem> &items) { (void)items; }
    /// ASREMOVEWATCH (only without sync from KST); nullopt: remove all.
    virtual void removeWatch(const std::optional<std::vector<std::string>> &calls) { (void)calls; }
};

struct DispatcherConfig {
    std::string server_name = "AS";       ///< upstream Server_Name
    bool watchlist_sync_with_kst = false; ///< upstream Watchlist_SyncWithKST
    std::string my_call;                  ///< own call, never added to the watch list
};

/// The band of a Win-Test frequency field in units of 100 Hz
/// ("1440000" → 144 MHz): qrg / 10000, if that is a band. Port of ASSetPath.
[[nodiscard]] Band bandFromQrg(std::string_view qrg);

class Dispatcher {
public:
    Dispatcher(DispatcherConfig config, Handler &handler);

    /// Handle one decoded message. Messages for other stations (dst is not
    /// the server name) are ignored. Returns the reply to broadcast, if any.
    [[nodiscard]] std::optional<Message> handle(const Message &m, std::chrono::system_clock::time_point now);

    [[nodiscard]] const DispatcherConfig &config() const noexcept { return m_config; }

private:
    std::optional<Message> setPath(const Message &m, std::chrono::system_clock::time_point now);
    void showPath(const Message &m);
    void watchlist(const Message &m);
    void addWatch(const Message &m);
    void removeWatch(const Message &m);

    DispatcherConfig m_config;
    Handler &m_handler;
};

} // namespace jetsked::net::wintest
