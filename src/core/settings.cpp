// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/core/settings.h"

#include "jetsked/core/band.h"
#include "jetsked/core/callsign.h"
#include "jetsked/core/logging.h"
#include "jetsked/core/maidenhead.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStringLiteral>
#include <QUrl>

#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <vector>

namespace jetsked {

namespace {
// Top-level QSettings keys are written to the INI "[General]" section.
constexpr QLatin1StringView kVersionKey{"version"};
constexpr QLatin1StringView kMirrorKey{"elevation/mirror"};
constexpr QLatin1StringView kModelKey{"elevation/model"};
constexpr QLatin1StringView kBestCaseKey{"path/best_case_elevation"};
constexpr QLatin1StringView kServerNameKey{"server/name"};
constexpr QLatin1StringView kUdpPortKey{"server/udp_port"};
constexpr QLatin1StringView kWebAddressKey{"server/web_address"};
constexpr QLatin1StringView kWebPortKey{"server/web_port"};
constexpr QLatin1StringView kPendingAreaKey{"elevation/pending_area"};
constexpr QLatin1StringView kMyCallKey{"station/my_call"};
constexpr QLatin1StringView kMyLocKey{"station/my_loc"};
constexpr QLatin1StringView kDxCallKey{"station/dx_call"};
constexpr QLatin1StringView kDxLocKey{"station/dx_loc"};
constexpr QLatin1StringView kBandKey{"station/band"};
constexpr QLatin1StringView kHistoryGroup{"history"};
constexpr QLatin1StringView kDxHistoryArray{"dx"};
constexpr QLatin1StringView kMapProviderKey{"map/provider"};
constexpr QLatin1StringView kFeedUrlKey{"planes/feed_url"};
constexpr QLatin1StringView kAcceptedTermsKey{"planes/accepted_terms"};
constexpr QLatin1StringView kFeedsKey{"planes/feeds"};
constexpr QLatin1StringView kOpenSkyIdKey{"planes/opensky_client_id"};
constexpr QLatin1StringView kOpenSkyRadiusKey{"planes/opensky_radius_km"};
constexpr QLatin1StringView kOpenSkyIntervalKey{"planes/opensky_interval_s"};
constexpr QLatin1StringView kMaxAltKey{"planes/max_alt_m"};
constexpr QLatin1StringView kChatCallKey{"chat/kst_call"};
constexpr QLatin1StringView kChatCategoryKey{"chat/kst_category"};
constexpr QLatin1StringView kChatHostKey{"chat/kst_host"};
constexpr QLatin1StringView kChatPortKey{"chat/kst_port"};
constexpr QLatin1StringView kRotatorHostKey{"rotator/host"};
constexpr QLatin1StringView kRotatorPortKey{"rotator/port"};
constexpr QLatin1StringView kRotatorIntervalKey{"rotator/interval_s"};
constexpr QLatin1StringView kRotatorMinAngleKey{"rotator/min_angle_deg"};
constexpr QLatin1StringView kRotatorElevationKey{"rotator/elevation"};
constexpr QLatin1StringView kRigHostKey{"rig/host"};
constexpr QLatin1StringView kRigPortKey{"rig/port"};

/// "south,west,north,east" in the C locale, or nothing if malformed.
std::optional<geo::GeoRect> areaFrom(const QString &text)
{
    const QStringList parts = text.split(u',');
    if (parts.size() != 4)
        return std::nullopt;
    std::array<double, 4> v{};
    for (std::size_t i = 0; i < v.size(); ++i) {
        bool ok = false;
        v.at(i) = parts.at(static_cast<qsizetype>(i)).trimmed().toDouble(&ok); // C locale
        if (!ok)
            return std::nullopt;
    }
    const geo::GeoRect r{.min_lat_deg = v[0], .min_lon_deg = v[1], .max_lat_deg = v[2], .max_lon_deg = v[3]};
    if (!geo::isValid({.lat_deg = r.min_lat_deg, .lon_deg = r.min_lon_deg}) ||
        !geo::isValid({.lat_deg = r.max_lat_deg, .lon_deg = r.max_lon_deg}) || r.min_lat_deg >= r.max_lat_deg)
        return std::nullopt;
    return r;
}

/// An upper-case call, or empty if \p v is not a valid call.
QString callOrEmpty(const QString &v)
{
    const QString c = v.trimmed().toUpper();
    return !c.isEmpty() && callsign::isValid(c.toStdString()) ? c : QString();
}

/// A locator as typed by upstream (pairs upper case, subsquares lower), or empty.
QString locOrEmpty(const QString &v)
{
    const auto n = maidenhead::normalize(v.trimmed().toStdString(), true);
    return n && maidenhead::isValid(*n) ? QString::fromStdString(*n) : QString();
}

bool isBand(const QString &b)
{
    return bands::parseEnumName(b.toStdString()).value_or(Band::None) != Band::None;
}

/// [history] dx: valid entries, newest first, without repeated (call, locator).
std::vector<DxHistoryEntry> readDxHistory(QSettings &ini)
{
    std::vector<DxHistoryEntry> out;
    ini.beginGroup(kHistoryGroup);
    const int n = ini.beginReadArray(kDxHistoryArray);
    for (int i = 0; i < n && out.size() < Settings::kDxHistoryMax; ++i) {
        ini.setArrayIndex(i);
        DxHistoryEntry e{.call = callOrEmpty(ini.value(QStringLiteral("call")).toString()),
                         .loc = locOrEmpty(ini.value(QStringLiteral("loc")).toString()),
                         .band = ini.value(QStringLiteral("band")).toString().trimmed(),
                         // ISO-8601 parsing does not depend on the locale
                         .time_utc = QDateTime::fromString(
                             ini.value(QStringLiteral("time")).toString().trimmed(), Qt::ISODate)};
        if (e.call.isEmpty() || e.loc.isEmpty() || !isBand(e.band) || !e.time_utc.isValid()) {
            qCWarning(jetsked_core) << "ignoring invalid DX history entry" << i + 1;
            continue;
        }
        e.time_utc = e.time_utc.toUTC();
        if (std::ranges::none_of(out,
                                 [&](const DxHistoryEntry &o) { return o.call == e.call && o.loc == e.loc; }))
            out.push_back(std::move(e));
    }
    ini.endArray();
    ini.endGroup();
    std::ranges::stable_sort(out, std::greater{}, &DxHistoryEntry::time_utc);
    return out;
}

void writeDxHistory(QSettings &ini, const std::vector<DxHistoryEntry> &history)
{
    ini.remove(kHistoryGroup);
    ini.beginGroup(kHistoryGroup);
    ini.beginWriteArray(kDxHistoryArray);
    const std::size_t n = std::min(history.size(), Settings::kDxHistoryMax);
    for (std::size_t i = 0; i < n; ++i) {
        const DxHistoryEntry &e = history[i];
        ini.setArrayIndex(static_cast<int>(i));
        ini.setValue(QStringLiteral("call"), e.call);
        ini.setValue(QStringLiteral("loc"), e.loc);
        ini.setValue(QStringLiteral("band"), e.band);
        ini.setValue(QStringLiteral("time"), e.time_utc.toUTC().toString(Qt::ISODate));
    }
    ini.endArray();
    ini.endGroup();
}

bool isServerName(const QString &n)
{
    if (n.isEmpty() || n.size() > 16)
        return false;
    return std::ranges::all_of(n,
                               [](QChar c) { return c.unicode() > 0x20 && c.unicode() < 0x7F && c != u'"'; });
}

/// A port from the INI file, or \p fallback (with a warning) if invalid.
quint16 port(const QSettings &ini, QLatin1StringView key, quint16 fallback)
{
    bool ok = false;
    const int p = ini.value(key, fallback).toInt(&ok);
    if (ok && p > 0 && p < 65536)
        return static_cast<quint16>(p);
    qCWarning(jetsked_core).noquote() << "ignoring invalid" << key << ini.value(key).toString();
    return fallback;
}

/// The URL as an https base ending in "/", or nullopt.
std::optional<QString> normalizedMirror(const QString &text)
{
    QUrl url(text.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != u"https" || url.host().isEmpty() || url.hasQuery() ||
        url.hasFragment() || !url.userInfo().isEmpty())
        return std::nullopt;
    if (!url.path().endsWith(u'/'))
        url.setPath(url.path() + u'/');
    return url.toString();
}

/// A host name or address as typed: not empty, no spaces or slashes
/// (resolved when connecting; core has no QtNetwork).
bool isHost(const QString &h)
{
    return !h.isEmpty() && !h.contains(u' ') && !h.contains(u'/');
}

/// The host from \p key, or \p fallback (with a warning) if invalid.
QString hostOr(const QSettings &ini, QLatin1StringView key, const QString &fallback)
{
    QString h = ini.value(key, fallback).toString().trimmed();
    if (isHost(h))
        return h;
    qCWarning(jetsked_core).noquote() << "ignoring invalid" << key << h;
    return fallback;
}

bool isKnownModel(const QString &m)
{
    return m == u"globe" || m == u"glo90" || m == u"glo30";
}
} // namespace

Result<Settings> Settings::load(const QString &file)
{
    Settings s;
    if (!QFileInfo::exists(file))
        return s;

    QSettings ini(file, QSettings::IniFormat); // not const: groups and arrays
    if (ini.status() != QSettings::NoError)
        return fail(QStringLiteral("cannot read settings file %1").arg(file));

    bool ok = false;
    const int version = ini.value(kVersionKey, kCurrentVersion).toInt(&ok);
    if (!ok || version < 1)
        return fail(QStringLiteral("invalid settings version in %1").arg(file));
    if (version > kCurrentVersion)
        return fail(
            QStringLiteral("settings file %1 is from a newer JetSked (version %2)").arg(file).arg(version));
    // Future: migrate older versions forward here, one step at a time.
    s.version = kCurrentVersion;

    const QString mirror = ini.value(kMirrorKey, s.elevation_mirror_url).toString();
    if (const auto url = normalizedMirror(mirror))
        s.elevation_mirror_url = *url;
    else
        qCWarning(jetsked_core).noquote()
            << "ignoring elevation mirror" << mirror << "(must be an https URL)";
    const QString model = ini.value(kModelKey, s.elevation_model).toString();
    if (isKnownModel(model))
        s.elevation_model = model;
    else
        qCWarning(jetsked_core).noquote() << "ignoring unknown elevation model" << model;
    s.best_case_elevation = ini.value(kBestCaseKey, s.best_case_elevation).toBool();
    s.elevation_pending_area = areaFrom(ini.value(kPendingAreaKey).toString());

    const QString name = ini.value(kServerNameKey, s.server_name).toString().trimmed();
    if (isServerName(name))
        s.server_name = name;
    else
        qCWarning(jetsked_core).noquote() << "ignoring invalid server name" << name;
    s.server_udp_port = port(ini, kUdpPortKey, s.server_udp_port);
    const QString address = ini.value(kWebAddressKey, s.web_address).toString().trimmed();
    // checked when the server binds (core has no QtNetwork)
    if (!address.isEmpty() && !address.contains(u' '))
        s.web_address = address;
    else
        qCWarning(jetsked_core).noquote() << "ignoring invalid web server address" << address;
    s.web_port = port(ini, kWebPortKey, s.web_port);

    s.my_call = callOrEmpty(ini.value(kMyCallKey).toString());
    s.my_loc = locOrEmpty(ini.value(kMyLocKey).toString());
    s.dx_call = callOrEmpty(ini.value(kDxCallKey).toString());
    s.dx_loc = locOrEmpty(ini.value(kDxLocKey).toString());
    const QString band = ini.value(kBandKey, s.band).toString().trimmed();
    if (isBand(band))
        s.band = band;
    s.dx_history = readDxHistory(ini);
    const QString provider = ini.value(kMapProviderKey, s.map_provider).toString().trimmed();
    if (!provider.isEmpty() && !provider.contains(u' '))
        s.map_provider = provider; // unknown keys fall back to OSM in the map
    const QString feed = ini.value(kFeedUrlKey).toString().trimmed();
    if (const QUrl u(feed);
        u.isValid() && (u.scheme() == u"http" || u.scheme() == u"https") && !u.host().isEmpty())
        s.feed_url = feed;
    s.accepted_terms = ini.value(kAcceptedTermsKey).toStringList();
    if (!ini.contains(kFeedsKey)) {
        if (!s.feed_url.isEmpty())
            s.feeds_enabled = {QStringLiteral("receiver")};
    } else {
        s.feeds_enabled.clear();
        for (const QString &f : ini.value(kFeedsKey).toStringList())
            if ((f == u"receiver" || f == u"adsblol" || f == u"opensky") && !s.feeds_enabled.contains(f))
                s.feeds_enabled.push_back(f);
    }
    s.opensky_client_id = ini.value(kOpenSkyIdKey).toString().trimmed();
    if (s.opensky_client_id.contains(u' ') || s.opensky_client_id.size() > 200)
        s.opensky_client_id.clear();
    const int os_radius = ini.value(kOpenSkyRadiusKey, s.opensky_radius_km).toInt(&ok);
    if (ok && os_radius >= 50 && os_radius <= 1000)
        s.opensky_radius_km = os_radius;
    const int os_interval = ini.value(kOpenSkyIntervalKey, s.opensky_interval_s).toInt(&ok);
    if (ok && os_interval >= 90 && os_interval <= 3600)
        s.opensky_interval_s = os_interval;
    const double max_alt = ini.value(kMaxAltKey, s.planes_max_alt_m).toDouble(&ok);
    if (ok && max_alt >= 1000.0 && max_alt <= 20'000.0)
        s.planes_max_alt_m = max_alt;

    s.kst_call = callOrEmpty(ini.value(kChatCallKey).toString());
    const int category = ini.value(kChatCategoryKey, s.kst_category).toInt(&ok);
    if (ok && category >= 1 && category <= 12)
        s.kst_category = category;
    const QString host = ini.value(kChatHostKey, s.kst_host).toString().trimmed();
    if (!host.isEmpty() && !host.contains(u' ') && !host.contains(u'/'))
        s.kst_host = host;
    else
        qCWarning(jetsked_core).noquote() << "ignoring invalid ON4KST host" << host;
    s.kst_port = port(ini, kChatPortKey, s.kst_port);

    s.rotator_host = hostOr(ini, kRotatorHostKey, s.rotator_host);
    s.rotator_port = port(ini, kRotatorPortKey, s.rotator_port);
    const int rot_interval = ini.value(kRotatorIntervalKey, s.rotator_interval_s).toInt(&ok);
    if (ok && rot_interval >= 1 && rot_interval <= 60)
        s.rotator_interval_s = rot_interval;
    const double min_angle = ini.value(kRotatorMinAngleKey, s.rotator_min_angle_deg).toDouble(&ok);
    if (ok && min_angle >= 0.0 && min_angle <= 45.0)
        s.rotator_min_angle_deg = min_angle;
    s.rotator_elevation = ini.value(kRotatorElevationKey, s.rotator_elevation).toBool();
    s.rig_host = hostOr(ini, kRigHostKey, s.rig_host);
    s.rig_port = port(ini, kRigPortKey, s.rig_port);
    return s;
}

Result<void> Settings::save(const QString &file) const
{
    if (!QDir().mkpath(QFileInfo(file).absolutePath()))
        return fail(QStringLiteral("cannot create directory for %1").arg(file));

    QSettings ini(file, QSettings::IniFormat);
    ini.setValue(kVersionKey, version);
    ini.setValue(kMirrorKey, elevation_mirror_url);
    ini.setValue(kModelKey, elevation_model);
    ini.setValue(kBestCaseKey, best_case_elevation);
    if (elevation_pending_area) {
        const auto &a = *elevation_pending_area;
        ini.setValue(kPendingAreaKey, QStringLiteral("%1,%2,%3,%4")
                                          .arg(a.min_lat_deg, 0, 'f', 4)
                                          .arg(a.min_lon_deg, 0, 'f', 4)
                                          .arg(a.max_lat_deg, 0, 'f', 4)
                                          .arg(a.max_lon_deg, 0, 'f', 4));
    } else {
        ini.remove(kPendingAreaKey);
    }
    ini.setValue(kServerNameKey, server_name);
    ini.setValue(kUdpPortKey, server_udp_port);
    ini.setValue(kWebAddressKey, web_address);
    ini.setValue(kWebPortKey, web_port);
    ini.setValue(kMyCallKey, my_call);
    ini.setValue(kMyLocKey, my_loc);
    ini.setValue(kDxCallKey, dx_call);
    ini.setValue(kDxLocKey, dx_loc);
    ini.setValue(kBandKey, band);
    writeDxHistory(ini, dx_history);
    ini.setValue(kMapProviderKey, map_provider);
    ini.setValue(kFeedUrlKey, feed_url);
    ini.setValue(kAcceptedTermsKey, accepted_terms);
    // an empty list is written as "none" so that it is not read as the default
    ini.setValue(kFeedsKey, feeds_enabled.isEmpty() ? QStringList{QStringLiteral("none")} : feeds_enabled);
    ini.setValue(kOpenSkyIdKey, opensky_client_id);
    ini.setValue(kOpenSkyRadiusKey, opensky_radius_km);
    ini.setValue(kOpenSkyIntervalKey, opensky_interval_s);
    ini.setValue(kMaxAltKey, planes_max_alt_m);
    ini.setValue(kChatCallKey, kst_call);
    ini.setValue(kChatCategoryKey, kst_category);
    ini.setValue(kChatHostKey, kst_host);
    ini.setValue(kChatPortKey, kst_port);
    ini.setValue(kRotatorHostKey, rotator_host);
    ini.setValue(kRotatorPortKey, rotator_port);
    ini.setValue(kRotatorIntervalKey, rotator_interval_s);
    ini.setValue(kRotatorMinAngleKey, rotator_min_angle_deg);
    ini.setValue(kRotatorElevationKey, rotator_elevation);
    ini.setValue(kRigHostKey, rig_host);
    ini.setValue(kRigPortKey, rig_port);
    ini.sync();
    if (ini.status() != QSettings::NoError)
        return fail(QStringLiteral("cannot write settings file %1").arg(file));
    qCDebug(jetsked_core) << "settings saved to" << file;
    return {};
}

} // namespace jetsked
