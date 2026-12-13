// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/net/wintest/dispatcher.h"

#include "jetsked/core/callsign.h"
#include "jetsked/core/maidenhead.h"
#include "jetsked/core/plane.h"
#include "jetsked/net/logging.h"

#include <QDateTime>
#include <QString>
#include <QTimeZone>

#include <algorithm>
#include <charconv>
#include <memory>
#include <ranges>

namespace jetsked::net::wintest {

namespace {

std::vector<std::string> split(std::string_view s, char sep)
{
    std::vector<std::string> out;
    for (const auto part : std::views::split(s, sep))
        out.emplace_back(part.begin(), part.end());
    return out;
}

/// Without quotes and surrounding blanks.
std::string clean(std::string_view s)
{
    std::string out;
    for (const char c : s)
        if (c != '"')
            out.push_back(c);
    const auto b = out.find_first_not_of(' ');
    if (b == std::string::npos)
        return {};
    return out.substr(b, out.find_last_not_of(' ') - b + 1);
}

std::string upper(std::string s)
{
    std::ranges::transform(s, s.begin(), [](unsigned char c) {
        return static_cast<char>((c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c);
    });
    return s;
}

/// The station fields of ASSETPATH/ASSHOWPATH: "<qrg>,<mycall>,<myloc>,<dxcall>,<dxloc>".
std::optional<PathQuery> pathQuery(const Message &m)
{
    const auto a = split(m.data, ',');
    if (a.size() < 5)
        return std::nullopt;
    PathQuery q;
    q.band = bandFromQrg(clean(a[0]));
    q.my = {.call = clean(a[1]), .loc = clean(a[2]).substr(0, 6)};
    q.dx = {.call = clean(a[3]), .loc = clean(a[4]).substr(0, 6)};
    for (const StationQuery *s : {&q.my, &q.dx})
        if (!callsign::isValid(s->call) || s->loc.size() < 4 || !maidenhead::isValid(s->loc))
            return std::nullopt;
    return q;
}

} // namespace

Band bandFromQrg(std::string_view qrg)
{
    long long v = 0;
    const char *begin = std::to_address(qrg.begin());
    const char *end = std::to_address(qrg.end());
    const auto [p, ec] = std::from_chars(begin, end, v);
    if (ec != std::errc{} || p != end || v <= 0)
        return Band::None;
    const long long mhz = v / 10000;
    for (const Band b : bands::kAll)
        if (static_cast<long long>(b) == mhz)
            return b;
    return Band::None;
}

std::vector<NearestEntry> nearestEntries(const std::vector<aircraft::NearestPlane> &planes)
{
    std::vector<NearestEntry> out;
    for (const auto &n : planes) {
        if (!n.crossing || n.potential <= 0)
            continue;
        out.push_back(NearestEntry{.call = n.plane.call.empty() ? n.plane.hex : n.plane.call,
                                   .category = planecategory::shortLabel(n.plane.category),
                                   .qrb_km = static_cast<int>(n.qrb_km),
                                   .potential = n.potential,
                                   .minutes = n.minutes.value_or(0)});
    }
    return out;
}

Dispatcher::Dispatcher(DispatcherConfig config, Handler &handler)
    : m_config(std::move(config)), m_handler(handler)
{}

std::optional<Message> Dispatcher::handle(const Message &m, std::chrono::system_clock::time_point now)
{
    if (m.dst != m_config.server_name)
        return std::nullopt;
    switch (m.id) {
    case MessageId::AsSetPath: return setPath(m, now);
    case MessageId::AsShowPath: showPath(m); break;
    case MessageId::AsWatchlist: watchlist(m); break;
    case MessageId::AsAddWatch: addWatch(m); break;
    case MessageId::AsRemoveWatch: removeWatch(m); break;
    default: break;
    }
    return std::nullopt;
}

std::optional<Message> Dispatcher::setPath(const Message &m, std::chrono::system_clock::time_point now)
{
    const auto q = pathQuery(m);
    if (!q || q->band == Band::None) {
        qCDebug(jetsked_net).noquote() << "ignoring ASSETPATH" << QString::fromStdString(m.data);
        return std::nullopt;
    }
    const auto planes = m_handler.setPath(*q);
    if (!planes) {
        qCWarning(jetsked_net).noquote() << "ASSETPATH failed:" << planes.error().message;
        return std::nullopt;
    }
    // DateTime.UtcNow.ToString("u"): "2026-12-13 09:13:27Z"
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(
        std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count(),
        QTimeZone::UTC);
    std::string data = t.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss'Z'")).toStdString();
    for (const std::string *f : {&q->my.call, &q->my.loc, &q->dx.call, &q->dx.loc})
        data += "," + *f;
    data += "," + std::to_string(planes->size());
    for (const auto &e : *planes)
        data += "," + e.call + "," + std::string(1, e.category) + "," + std::to_string(e.qrb_km) + "," +
                std::to_string(e.potential) + "," + std::to_string(e.minutes);
    return Message{
        .id = MessageId::AsNearest, .src = m_config.server_name, .dst = m.src, .data = data, .extra = {}};
}

void Dispatcher::showPath(const Message &m)
{
    if (const auto q = pathQuery(m))
        m_handler.showPath(*q);
}

void Dispatcher::watchlist(const Message &m)
{
    if (!m_config.watchlist_sync_with_kst)
        return;
    const auto a = split(m.data, ',');
    std::vector<WatchItem> items;
    for (std::size_t i = 1; i + 1 < a.size(); i += 2) {
        WatchItem w{.call = upper(clean(a[i])), .loc = upper(clean(a[i + 1])), .checked = false};
        if (!callsign::isValid(w.call) || !maidenhead::isValid(w.loc) ||
            w.call == callsign::cut(m_config.my_call))
            continue;
        items.push_back(std::move(w));
    }
    m_handler.replaceWatchlist(items);
}

void Dispatcher::addWatch(const Message &m)
{
    if (m_config.watchlist_sync_with_kst || m.data.find(',') == std::string::npos)
        return;
    const auto a = split(m.data, ',');
    if ((a.size() - 1) % 3 != 0)
        return;
    std::vector<WatchItem> items;
    for (std::size_t i = 1; i + 2 < a.size(); i += 3) {
        WatchItem w{
            .call = upper(clean(a[i])), .loc = upper(clean(a[i + 1])), .checked = clean(a[i + 2]) == "1"};
        if (!callsign::isValid(w.call) || w.call == callsign::cut(m_config.my_call))
            continue;
        if (!w.loc.empty() && !maidenhead::isValid(w.loc))
            continue;
        items.push_back(std::move(w));
    }
    if (!items.empty())
        m_handler.addWatch(items);
}

void Dispatcher::removeWatch(const Message &m)
{
    if (m_config.watchlist_sync_with_kst)
        return;
    if (m.data.find(',') == std::string::npos) {
        m_handler.removeWatch(std::nullopt);
        return;
    }
    const auto a = split(m.data, ',');
    std::vector<std::string> calls;
    for (std::size_t i = 1; i < a.size(); ++i)
        calls.push_back(upper(clean(a[i])));
    m_handler.removeWatch(calls);
}

} // namespace jetsked::net::wintest
