// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/core/paths.h"

#include <QDir>
#include <QStringLiteral>
#include <QtEnvironmentVariables>

namespace jetsked {

namespace {

QString xdgDir(const char *variable, const QString &fallbackUnderHome)
{
    QString base = qEnvironmentVariable(variable);
    if (base.isEmpty() || !QDir::isAbsolutePath(base)) // the spec says to ignore relative paths
        base = QDir::home().filePath(fallbackUnderHome);
    return QDir(base).filePath(QStringLiteral("jetsked"));
}

} // namespace

Paths Paths::resolve()
{
    const QString home = qEnvironmentVariable("JETSKED_HOME");
    if (!home.isEmpty())
        return portable(home);
    return Paths{
        .config = xdgDir("XDG_CONFIG_HOME", QStringLiteral(".config")),
        .data = xdgDir("XDG_DATA_HOME", QStringLiteral(".local/share")),
        .cache = xdgDir("XDG_CACHE_HOME", QStringLiteral(".cache")),
        .state = xdgDir("XDG_STATE_HOME", QStringLiteral(".local/state")),
    };
}

Paths Paths::portable(const QString &root)
{
    const QDir dir(QDir(root).absolutePath());
    return Paths{
        .config = dir.filePath(QStringLiteral("config")),
        .data = dir.filePath(QStringLiteral("data")),
        .cache = dir.filePath(QStringLiteral("cache")),
        .state = dir.filePath(QStringLiteral("state")),
    };
}

QString Paths::settingsFile() const
{
    return QDir(config).filePath(QStringLiteral("jetsked.ini"));
}

QString Paths::logDirectory() const
{
    return QDir(state).filePath(QStringLiteral("log"));
}

bool Paths::ensureExist() const
{
    bool ok = true;
    for (const QString &dir : {config, data, cache, state, logDirectory()})
        ok = QDir().mkpath(dir) && ok;
    return ok;
}

} // namespace jetsked
