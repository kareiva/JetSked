// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/core/settings.h"

#include "jetsked/core/logging.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStringLiteral>

namespace jetsked {

namespace {
// Top-level QSettings keys are written to the INI "[General]" section.
constexpr QLatin1StringView kVersionKey{"version"};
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
    return s;
}

Result<void> Settings::save(const QString &file) const
{
    if (!QDir().mkpath(QFileInfo(file).absolutePath()))
        return fail(QStringLiteral("cannot create directory for %1").arg(file));

    QSettings ini(file, QSettings::IniFormat);
    ini.setValue(kVersionKey, version);
    ini.sync();
    if (ini.status() != QSettings::NoError)
        return fail(QStringLiteral("cannot write settings file %1").arg(file));
    qCDebug(jetsked_core) << "settings saved to" << file;
    return {};
}

} // namespace jetsked
