// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/core/log.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QStringLiteral>

#include <cstdio>
#include <memory>

namespace jetsked::log {

namespace {

QMutex g_mutex;
std::unique_ptr<QFile> g_file; // guarded by g_mutex
QtMessageHandler g_previous = nullptr;

const char *levelName(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg: return "debug";
    case QtInfoMsg: return "info";
    case QtWarningMsg: return "warning";
    case QtCriticalMsg: return "critical";
    case QtFatalMsg: return "fatal";
    }
    return "?";
}

void handler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    const QByteArray line =
        QStringLiteral("%1 %2 [%3] %4\n")
            .arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs),
                 QString::fromLatin1(levelName(type)),
                 QString::fromLatin1(context.category ? context.category : "default"), message)
            .toUtf8();

    const QMutexLocker lock(&g_mutex);
    (void)std::fwrite(line.constData(), 1, static_cast<std::size_t>(line.size()), stderr);
    if (g_file) {
        g_file->write(line);
        g_file->flush();
    }
}

} // namespace

Result<void> install(const QString &directory)
{
    const QMutexLocker lock(&g_mutex);
    g_file.reset();
    if (!directory.isEmpty()) {
        if (!QDir().mkpath(directory))
            return fail(QStringLiteral("cannot create log directory %1").arg(directory));
        auto file = std::make_unique<QFile>(QDir(directory).filePath(QStringLiteral("jetsked.log")));
        if (!file->open(QIODevice::Append | QIODevice::Text))
            return fail(QStringLiteral("cannot open log file %1").arg(file->fileName()));
        g_file = std::move(file);
    }
    QtMessageHandler previous = qInstallMessageHandler(handler);
    if (previous != handler)
        g_previous = previous;
    return {};
}

void uninstall()
{
    qInstallMessageHandler(g_previous);
    const QMutexLocker lock(&g_mutex);
    g_file.reset();
}

} // namespace jetsked::log
