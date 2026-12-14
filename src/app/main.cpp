// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "mainwindow.h"

#include "jetsked/core/log.h"
#include "jetsked/core/paths.h"
#include "jetsked/version.h"

#include <QApplication>
#include <QIcon>
#include <QStringLiteral>

#include <cstdio>

int main(int argc, char *argv[])
{
    // Before the QApplication exists: Qt registers the app ID with the desktop
    // portal while it starts up. Set afterwards, the registration comes after
    // Qt's first portal calls and the portal refuses it ("Connection already
    // associated with an application ID").
    QApplication::setApplicationName(QStringLiteral("JetSked"));
    QApplication::setApplicationVersion(QString::fromLatin1(jetsked::kVersionFull));
    QApplication::setDesktopFileName(QString::fromLatin1(jetsked::kApplicationId));
    const QApplication app(argc, argv);
    // the installed theme icon, else the copy built into the binary
    QIcon fallback;
    for (const char *size : {"32x32", "64x64", "256x256"})
        fallback.addFile(
            QStringLiteral(":/icons/%1/apps/io.github.kareiva.JetSked.png").arg(QLatin1StringView(size)));
    QApplication::setWindowIcon(QIcon::fromTheme(QString::fromLatin1(jetsked::kApplicationId), fallback));

    const auto paths = jetsked::Paths::resolve();
    if (!paths.ensureExist())
        (void)std::fprintf(stderr, "jetsked: cannot create the JetSked directories\n");
    if (auto r = jetsked::log::install(paths.logDirectory()); !r)
        (void)std::fprintf(stderr, "%s\n", qPrintable(r.error().message));

    jetsked::app::MainWindow window;
    window.show();
    window.firstRunIfNeeded();
    return QApplication::exec();
}
