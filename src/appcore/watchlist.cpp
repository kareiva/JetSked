// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/appcore/watchlist.h"

#include "jetsked/appcore/logging.h"
#include "jetsked/core/maidenhead.h"
#include "jetsked/stations/station_db.h"

#include <algorithm>
#include <utility>

namespace jetsked::appcore {

std::optional<geo::GeoPoint> LocatorLookup::position(std::string_view call, std::string_view loc)
{
    (void)call;
    return maidenhead::toLatLon(loc);
}

std::optional<std::string> LocatorLookup::lastLocator(std::string_view call)
{
    (void)call;
    return std::nullopt;
}

std::optional<geo::GeoPoint> DatabaseLookup::position(std::string_view call, std::string_view loc)
{
    if (auto l = m_db.findOrCreate(call, loc))
        return l->position;
    else
        qCWarning(jetsked_appcore).noquote() << "station lookup failed:" << l.error().message;
    return maidenhead::toLatLon(loc);
}

std::optional<std::string> DatabaseLookup::lastLocator(std::string_view call)
{
    auto l = m_db.find(call);
    if (!l) {
        qCWarning(jetsked_appcore).noquote() << "station lookup failed:" << l.error().message;
        return std::nullopt;
    }
    if (!*l)
        return std::nullopt;
    return (*l)->loc;
}

Watchlist::Watchlist(WatchlistConfig config, std::vector<WatchlistItem> items)
    : m_config(config), m_items(std::move(items))
{}

bool Watchlist::outOfRange(const geo::GeoPoint &p) const
{
    return geo::distanceKm(m_config.my_position, p) > m_config.path_max_length_km;
}

std::optional<std::size_t> Watchlist::indexOf(std::string_view call, std::string_view loc) const
{
    const auto it =
        std::ranges::find_if(m_items, [&](const WatchlistItem &i) { return i.call == call && i.loc == loc; });
    if (it == m_items.end())
        return std::nullopt;
    return static_cast<std::size_t>(it - m_items.begin());
}

bool Watchlist::replace(std::span<const net::wintest::WatchItem> items, StationLookup &lookup)
{
    // port of MapDlg.cs:ASWatchlist. The dispatcher has already dropped
    // invalid calls/locators and the own call.
    const std::vector<WatchlistItem> before = m_items;
    std::vector<bool> keep(m_items.size());
    for (std::size_t i = 0; i < m_items.size(); ++i)
        keep[i] = m_items[i].checked; // "mark all items to remove which are not currently tracked"
    for (const auto &w : items) {
        // upstream threw out of the whole message on a lookup failure; JetSked skips the station
        const auto p = lookup.position(w.call, w.loc);
        if (!p)
            continue;
        const bool oor = outOfRange(*p);
        if (const auto i = indexOf(w.call, w.loc)) {
            keep[*i] = true;
            m_items[*i].out_of_range = oor;
        } else {
            m_items.push_back(
                {.call = w.call, .loc = w.loc, .checked = false, .selected = false, .out_of_range = oor});
            keep.push_back(true);
        }
    }
    std::vector<WatchlistItem> kept;
    kept.reserve(m_items.size());
    for (std::size_t i = 0; i < m_items.size(); ++i)
        if (keep[i])
            kept.push_back(std::move(m_items[i]));
    m_items = std::move(kept);
    return m_items != before;
}

bool Watchlist::add(std::span<const net::wintest::WatchItem> items, StationLookup &lookup)
{
    // port of MapDlg.cs:ASAddWatch
    const std::vector<WatchlistItem> before = m_items;
    for (const auto &w : items) {
        std::string loc = w.loc;
        if (loc.empty())
            loc = lookup.lastLocator(w.call).value_or(std::string{});
        if (!maidenhead::isValid(loc))
            continue;
        const auto p = lookup.position(w.call, loc);
        if (!p)
            continue;
        const bool oor = outOfRange(*p);
        if (const auto i = indexOf(w.call, loc)) {
            m_items[*i].out_of_range = oor;
            if (!oor)
                m_items[*i].checked = w.checked;
        } else {
            m_items.push_back({.call = w.call,
                               .loc = loc,
                               .checked = !oor && w.checked,
                               .selected = false,
                               .out_of_range = oor});
        }
    }
    return m_items != before;
}

bool Watchlist::remove(const std::optional<std::vector<std::string>> &calls)
{
    // port of MapDlg.cs:ASRemoveWatch
    const std::size_t before = m_items.size();
    if (!calls)
        m_items.clear();
    else
        std::erase_if(m_items, [&](const WatchlistItem &i) { return std::ranges::contains(*calls, i.call); });
    return m_items.size() != before;
}

bool Watchlist::insertShown(std::string_view call, std::string_view loc, double qrb_km)
{
    // port of MapDlg.cs:UpdatePaths, single mode
    bool changed = false;
    if (!indexOf(call, loc)) {
        m_items.insert(m_items.begin(), WatchlistItem{.call = std::string(call),
                                                      .loc = std::string(loc),
                                                      .checked = false,
                                                      .selected = false,
                                                      .out_of_range = qrb_km > m_config.path_max_length_km});
        changed = true;
    }
    if (m_items.size() > m_config.max_count) {
        m_items.resize(m_config.max_count);
        changed = true;
    }
    return changed;
}

bool Watchlist::setChecked(std::string_view call, std::string_view loc, bool checked)
{
    const auto i = indexOf(call, loc);
    if (!i || m_items[*i].checked == checked)
        return false;
    m_items[*i].checked = checked;
    return true;
}

bool Watchlist::setSelected(std::string_view call, std::string_view loc, bool selected)
{
    const auto i = indexOf(call, loc);
    if (!i || m_items[*i].selected == selected)
        return false;
    m_items[*i].selected = selected;
    return true;
}

std::vector<WatchlistItem> Watchlist::checkedItems() const
{
    std::vector<WatchlistItem> out;
    std::ranges::copy_if(m_items, std::back_inserter(out), [](const WatchlistItem &i) { return i.checked; });
    return out;
}

bool Watchlist::anyChecked() const noexcept
{
    return std::ranges::any_of(m_items, [](const WatchlistItem &i) { return i.checked; });
}

} // namespace jetsked::appcore
