// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The watch list: DX stations whose paths are shown together in multi-path
// mode. Port of AirScout/Watchlist.cs and of the list handling in
// AirScout/MapDlg.cs: ASWatchlist, ASAddWatch, ASRemoveWatch (~7312–7560)
// and the single-path insertion in UpdatePaths (~4480).
//
// A plain value class, not thread-safe. Whoever owns it (the GUI model, or a
// worker that feeds it from the Win-Test dispatcher) applies the changes on
// its own thread and publishes copies. A StationLookup backed by the
// station database must be used on the thread that opened the database.

#include "jetsked/core/geo.h"
#include "jetsked/net/wintest/dispatcher.h"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace jetsked::stations {
class StationDatabase;
}

namespace jetsked::appcore {

/// Port of WatchlistItem (without the transient Remove flag).
struct WatchlistItem {
    std::string call;
    std::string loc;
    bool checked = false;      ///< its path is shown in multi-path mode
    bool selected = false;     ///< highlighted in the list
    bool out_of_range = false; ///< farther away than the maximum path length
    bool operator==(const WatchlistItem &) const = default;
};

/// Where watch-list stations are.
class StationLookup {
public:
    virtual ~StationLookup() = default;
    /// Position of \p call at \p loc (upstream LocationFindOrCreate: a stored
    /// position, else the locator's centre). nullopt: skip the station.
    [[nodiscard]] virtual std::optional<geo::GeoPoint> position(std::string_view call,
                                                                std::string_view loc) = 0;
    /// The most recent locator stored for \p call (LocationFindLastRecent).
    [[nodiscard]] virtual std::optional<std::string> lastLocator(std::string_view call) = 0;
};

/// Positions from the locator alone; no stored locators.
class LocatorLookup final : public StationLookup {
public:
    [[nodiscard]] std::optional<geo::GeoPoint> position(std::string_view call, std::string_view loc) override;
    [[nodiscard]] std::optional<std::string> lastLocator(std::string_view call) override;
};

/// Positions from the station database; a new (call, locator) pair is
/// stored, as upstream's LocationFindOrCreate did. Errors fall back to the
/// locator's centre. The database is not owned.
class DatabaseLookup final : public StationLookup {
public:
    explicit DatabaseLookup(stations::StationDatabase &db) : m_db(db) {}
    [[nodiscard]] std::optional<geo::GeoPoint> position(std::string_view call, std::string_view loc) override;
    [[nodiscard]] std::optional<std::string> lastLocator(std::string_view call) override;

private:
    stations::StationDatabase &m_db;
};

struct WatchlistConfig {
    geo::GeoPoint my_position;
    double path_max_length_km = 1000.0; ///< upstream Path_MaxLength
    std::size_t max_count = 1000;       ///< upstream Watchlist_MaxCount
};

class Watchlist {
public:
    explicit Watchlist(WatchlistConfig config = {}, std::vector<WatchlistItem> items = {});

    [[nodiscard]] const std::vector<WatchlistItem> &items() const noexcept { return m_items; }
    [[nodiscard]] const WatchlistConfig &config() const noexcept { return m_config; }
    /// New position or maximum length; out_of_range is recomputed on the next update.
    void setConfig(const WatchlistConfig &config) { m_config = config; }

    /// ASWATCHLIST (sync with KST): the complete list of logged-in stations.
    /// Unchecked entries that are not in \p items are dropped; checked ones
    /// stay. New stations are appended. Returns whether the list changed.
    bool replace(std::span<const net::wintest::WatchItem> items, StationLookup &lookup);

    /// ASADDWATCH: add or update stations. An empty locator is taken from
    /// lookup.lastLocator(); a station out of range is never checked, and an
    /// existing one keeps its checked state when it is out of range.
    bool add(std::span<const net::wintest::WatchItem> items, StationLookup &lookup);

    /// ASREMOVEWATCH: remove every entry of these calls; nullopt removes all.
    bool remove(const std::optional<std::vector<std::string>> &calls);

    /// Single-path mode: put the DX station shown on top of the list unless
    /// (call, 6-character locator) is in it already, then trim the list to
    /// max_count. Port of UpdatePaths.
    bool insertShown(std::string_view call, std::string_view loc, double qrb_km);

    bool setChecked(std::string_view call, std::string_view loc, bool checked);
    bool setSelected(std::string_view call, std::string_view loc, bool selected);

    /// The checked entries, in list order: the paths of multi-path mode.
    [[nodiscard]] std::vector<WatchlistItem> checkedItems() const;
    /// Upstream played on ASADDWATCH if this holds and paused on
    /// ASREMOVEWATCH if not.
    [[nodiscard]] bool anyChecked() const noexcept;

    /// Index of (call, loc), as Watchlist.IndexOf.
    [[nodiscard]] std::optional<std::size_t> indexOf(std::string_view call, std::string_view loc) const;

private:
    [[nodiscard]] bool outOfRange(const geo::GeoPoint &p) const;

    WatchlistConfig m_config;
    std::vector<WatchlistItem> m_items;
};

} // namespace jetsked::appcore
