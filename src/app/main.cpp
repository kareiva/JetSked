// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "mainwindow.h"

#include "jetsked/core/log.h"
#include "jetsked/core/paths.h"
#include "jetsked/version.h"

#include <QApplication>
#include <QStringLiteral>

#include <cstdio>

int main(int argc, char *argv[])
{
    const QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("JetSked"));
    QApplication::setApplicationVersion(QString::fromLatin1(jetsked::kVersionFull));
    QApplication::setDesktopFileName(QString::fromLatin1(jetsked::kApplicationId));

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
