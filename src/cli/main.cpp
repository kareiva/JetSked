// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/core/log.h"
#include "jetsked/core/paths.h"
#include "jetsked/version.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QStringLiteral>
#include <QTextStream>

#include <cstdio>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("jetsked-cli"));
    QCoreApplication::setApplicationVersion(QString::fromLatin1(jetsked::kVersionFull));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("JetSked: aircraft-scatter propagation prediction (command line)."));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption pathsOption(QStringLiteral("paths"),
                                         QStringLiteral("Print the config, data, cache and state directories."));
    parser.addOption(pathsOption);
    parser.addPositionalArgument(QStringLiteral("command"),
                                 QStringLiteral("One of: path, horizon, server (not implemented yet)."));
    parser.process(app);

    if (auto r = jetsked::log::install(); !r) {
        std::fprintf(stderr, "%s\n", qPrintable(r.error().message));
        return 1;
    }

    QTextStream out(stdout);
    if (parser.isSet(pathsOption)) {
        const auto paths = jetsked::Paths::resolve();
        out << "config: " << paths.config << '\n'
            << "data:   " << paths.data << '\n'
            << "cache:  " << paths.cache << '\n'
            << "state:  " << paths.state << '\n';
        return 0;
    }

    if (!parser.positionalArguments().isEmpty()) {
        const QString command = parser.positionalArguments().first();
        // Subcommands arrive with their milestones (TODO.md).
        if (command == u"path" || command == u"horizon" || command == u"server") {
            QTextStream(stderr) << "jetsked-cli: '" << command << "' is not implemented yet\n";
            return 3;
        }
        QTextStream(stderr) << "jetsked-cli: unknown command '" << command << "'\n";
        return 2;
    }

    parser.showHelp(0);
}
