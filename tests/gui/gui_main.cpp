// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Catch2 main for the widget tests: a QApplication must exist before any
// widget is created. The tests always draw offscreen, also when CTest only
// lists them (test discovery does not get the test environment): the desktop
// platform theme would load fontconfig/Pango, whose caches LeakSanitizer
// reports as leaks.

#include <catch2/catch_session.hpp>

#include <QApplication>
#include <QtGlobal>

int main(int argc, char *argv[])
{
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    const QApplication app(argc, argv);
    return Catch::Session().run(argc, argv);
}
