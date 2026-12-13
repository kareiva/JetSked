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

#include "commands.h"

int main(int argc, char *argv[])
{
    const QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("jetsked-cli"));
    QCoreApplication::setApplicationVersion(QString::fromLatin1(jetsked::kVersionFull));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("JetSked: aircraft-scatter propagation prediction (command line)."));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption pathsOption(
        QStringLiteral("paths"), QStringLiteral("Print the config, data, cache and state directories."));
    parser.addOption(pathsOption);
    parser.addPositionalArgument(
        QStringLiteral("command"),
        QStringLiteral("loc, qrb, elevation, path, horizon, station, nearest, aircraft; later: server."));
    parser.addPositionalArgument(QStringLiteral("args"), QStringLiteral("Arguments of the command."),
                                 QStringLiteral("[args...]"));
    // Negative coordinates ("loc -33.9 151.2") must not be taken for options.
    parser.setOptionsAfterPositionalArgumentsMode(QCommandLineParser::ParseAsPositionalArguments);
    parser.process(app);

    if (auto r = jetsked::log::install(); !r) {
        (void)std::fprintf(stderr, "%s\n", qPrintable(r.error().message));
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
        const QStringList args = parser.positionalArguments().mid(1);
        QTextStream err(stderr);
        if (command == u"loc")
            return jetsked::cli::runLoc(args, out, err);
        if (command == u"qrb")
            return jetsked::cli::runQrb(args, out, err);
        if (command == u"elevation")
            return jetsked::cli::runElevation(args, out, err);
        // Further subcommands arrive with their milestones (TODO.md).
        if (command == u"path")
            return jetsked::cli::runPath(args, out, err);
        if (command == u"horizon")
            return jetsked::cli::runHorizon(args, out, err);
        if (command == u"nearest")
            return jetsked::cli::runNearest(args, out, err);
        if (command == u"station")
            return jetsked::cli::runStation(args, out, err);
        if (command == u"aircraft")
            return jetsked::cli::runAircraft(args, out, err);
        if (command == u"server") {
            QTextStream(stderr) << "jetsked-cli: 'server' is not implemented yet\n";
            return 3;
        }
        QTextStream(stderr) << "jetsked-cli: unknown command '" << command << "'\n";
        return 2;
    }

    parser.showHelp(0);
}
