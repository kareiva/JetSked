// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/core/settings.h"

#include "jetsked/core/logging.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStringLiteral>
#include <QUrl>

#include <algorithm>
#include <optional>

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

    const QSettings ini(file, QSettings::IniFormat);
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
    ini.setValue(kServerNameKey, server_name);
    ini.setValue(kUdpPortKey, server_udp_port);
    ini.setValue(kWebAddressKey, web_address);
    ini.setValue(kWebPortKey, web_port);
    ini.sync();
    if (ini.status() != QSettings::NoError)
        return fail(QStringLiteral("cannot write settings file %1").arg(file));
    qCDebug(jetsked_core) << "settings saved to" << file;
    return {};
}

} // namespace jetsked
