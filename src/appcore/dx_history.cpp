// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/appcore/dx_history.h"

#include "jetsked/core/band.h"
#include "jetsked/core/callsign.h"
#include "jetsked/core/geo.h"
#include "jetsked/core/maidenhead.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace jetsked::appcore {

DxHistory::DxHistory(std::vector<DxHistoryEntry> entries, std::size_t max_entries)
    : m_entries(std::move(entries)), m_max(std::max<std::size_t>(max_entries, 1))
{
    if (m_entries.size() > m_max)
        m_entries.resize(m_max);
}

namespace {
/// (call, locator) as stored: upper-case call, normalised locator; nothing if invalid.
std::optional<std::pair<QString, QString>> key(const QString &call, const QString &loc)
{
    const QString c = call.trimmed().toUpper();
    if (c.isEmpty() || !callsign::isValid(c.toStdString()))
        return std::nullopt;
    const auto l = maidenhead::normalize(loc.trimmed().toStdString(), true);
    if (!l || !maidenhead::isValid(*l))
        return std::nullopt;
    return std::pair{c, QString::fromStdString(*l)};
}
} // namespace

std::optional<std::size_t> DxHistory::indexOf(const QString &call, const QString &loc) const
{
    const auto k = key(call, loc);
    if (!k)
        return std::nullopt;
    const auto it = std::ranges::find_if(
        m_entries, [&](const DxHistoryEntry &o) { return o.call == k->first && o.loc == k->second; });
    if (it == m_entries.end())
        return std::nullopt;
    return static_cast<std::size_t>(it - m_entries.begin());
}

bool DxHistory::record(const QString &call, const QString &loc, const QString &band, const QDateTime &when)
{
    const auto k = key(call, loc);
    if (!k || bands::parseEnumName(band.toStdString()).value_or(Band::None) == Band::None || !when.isValid())
        return false;

    if (const auto i = indexOf(k->first, k->second))
        m_entries.erase(std::next(m_entries.begin(), static_cast<std::ptrdiff_t>(*i)));
    DxHistoryEntry e{.call = k->first, .loc = k->second, .band = band, .time_utc = when.toUTC()};
    m_entries.insert(m_entries.begin(), std::move(e));
    if (m_entries.size() > m_max)
        m_entries.resize(m_max);
    return true;
}

bool DxHistory::remove(std::size_t index)
{
    if (index >= m_entries.size())
        return false;
    m_entries.erase(std::next(m_entries.begin(), static_cast<std::ptrdiff_t>(index)));
    return true;
}

std::optional<double> DxHistory::distanceKm(const QString &my_loc, const DxHistoryEntry &entry)
{
    const auto my = maidenhead::toLatLon(my_loc.trimmed().toStdString());
    const auto dx = maidenhead::toLatLon(entry.loc.toStdString());
    if (!my || !dx)
        return std::nullopt;
    return geo::distanceKm(*my, *dx);
}

} // namespace jetsked::appcore
