// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// `jetsked-cli aircraft`: aircraft reference data lookups and the opt-in
// tar1090-db download.

#include "jetsked/aircraft/aircraft_db.h"
#include "jetsked/aircraft/plane_checker.h"
#include "jetsked/aircraft/tar1090_db.h"
#include "jetsked/core/paths.h"

#include <QDir>

#include "commands.h"

namespace jetsked::cli {

namespace {

namespace ac = jetsked::aircraft;

constexpr const char *kUsage = "usage: jetsked-cli aircraft lookup HEX\n"
                               "       jetsked-cli aircraft type DESIGNATOR\n"
                               "       jetsked-cli aircraft airline CODE\n"
                               "       jetsked-cli aircraft airport CODE\n"
                               "       jetsked-cli aircraft fetch-tar1090db [--url URL]\n";

QString str(const std::string &s)
{
    return s.empty() ? QStringLiteral("-") : QString::fromStdString(s);
}

int failed(QTextStream &err, const Error &e)
{
    err << "jetsked-cli aircraft: " << e.message << '\n';
    return kExitData;
}

int missing(QTextStream &err, const QString &what)
{
    err << "jetsked-cli aircraft: " << what << " is not in the aircraft database\n";
    return kExitData;
}

int lookup(const ac::AircraftDatabase &db, const QString &hex, QTextStream &out, QTextStream &err)
{
    if (!ac::normalizedHex(hex.toStdString())) {
        err << "jetsked-cli aircraft: '" << hex << "' is not a 6-digit ICAO hex address\n";
        return kExitUsage;
    }
    auto a = db.aircraftByHex(hex.toStdString());
    if (!a)
        return failed(err, a.error());
    if (!*a)
        return missing(err, hex.trimmed().toUpper());
    out << "hex:          " << str((*a)->hex) << '\n'
        << "registration: " << str((*a)->reg) << '\n'
        << "type:         " << str((*a)->type_code) << '\n'
        << "call:         " << str((*a)->call) << '\n';
    auto prefix = db.registrationPrefix((*a)->reg);
    if (prefix && *prefix)
        out << "country:      " << str((*prefix)->country) << '\n';
    if ((*a)->type_code.empty())
        return kExitOk;
    auto t = db.typeByIcao((*a)->type_code);
    if (t && *t)
        out << "model:        " << str((*t)->manufacturer) << ' ' << str((*t)->model) << '\n'
            << "category:     " << QString::fromLatin1(planecategory::label((*t)->category)) << '\n';
    return kExitOk;
}

int type(const ac::AircraftDatabase &db, const QString &code, QTextStream &out, QTextStream &err)
{
    auto t = db.typeByIcao(code.toStdString());
    if (!t)
        return failed(err, t.error());
    if (!*t)
        return missing(err, code.trimmed().toUpper());
    out << "type:         " << str((*t)->icao) << '\n'
        << "manufacturer: " << str((*t)->manufacturer) << '\n'
        << "model:        " << str((*t)->model) << '\n'
        << "category:     " << QString::fromLatin1(planecategory::label((*t)->category)) << '\n';
    return kExitOk;
}

int airline(const ac::AircraftDatabase &db, const QString &code, QTextStream &out, QTextStream &err)
{
    const std::string c = code.trimmed().toStdString();
    auto a = c.size() == 2 ? db.airlineByIata(c) : db.airlineForCallsign(c);
    if (!a)
        return failed(err, a.error());
    if (!*a)
        return missing(err, code.trimmed().toUpper());
    out << "airline: " << str((*a)->name) << '\n'
        << "icao:    " << str((*a)->icao) << '\n'
        << "iata:    " << str((*a)->iata) << '\n'
        << "country: " << str((*a)->country) << '\n';
    return kExitOk;
}

int airport(const ac::AircraftDatabase &db, const QString &code, QTextStream &out, QTextStream &err)
{
    const std::string c = code.trimmed().toStdString();
    auto a = c.size() == 3 ? db.airportByIata(c) : db.airportByIcao(c);
    if (!a)
        return failed(err, a.error());
    if (!*a)
        return missing(err, code.trimmed().toUpper());
    out << "airport:   " << str((*a)->name) << '\n'
        << "icao:      " << str((*a)->icao) << '\n'
        << "iata:      " << str((*a)->iata) << '\n'
        << "position:  " << QString::number((*a)->position.lat_deg, 'f', 6) << ' '
        << QString::number((*a)->position.lon_deg, 'f', 6) << '\n'
        << "elevation: " << QString::number((*a)->alt_m, 'f', 0) << " m\n"
        << "country:   " << str((*a)->country) << '\n';
    return kExitOk;
}

int fetchTar1090(ac::AircraftDatabase &db, const Paths &paths, const QStringList &args, QTextStream &out,
                 QTextStream &err)
{
    QUrl url = ac::tar1090DbDefaultUrl();
    for (qsizetype i = 0; i < args.size(); ++i) {
        if (args[i] == u"--url" && i + 1 < args.size()) {
            url = QUrl(args[++i]);
        } else {
            err << kUsage;
            return kExitUsage;
        }
    }
    if (!url.isValid() || url.scheme() != u"https") {
        err << "jetsked-cli aircraft: the URL must be an https URL\n";
        return kExitUsage;
    }
    out << ac::tar1090DbAttribution() << '\n' << "downloading " << url.toDisplayString() << " ...\n";
    out.flush();
    const ac::Tar1090Db t(url, QDir(paths.data).filePath(QStringLiteral("tar1090-db")));
    auto r = t.fetch(db);
    if (!r)
        return failed(err, r.error());
    out << r->parsed << " aircraft read, " << r->imported << " imported, " << r->skipped
        << " malformed lines skipped\n";
    return kExitOk;
}

} // namespace

int runAircraft(const QStringList &args, QTextStream &out, QTextStream &err)
{
    const QString sub = args.value(0);
    const bool fetch = sub == u"fetch-tar1090db";
    if (!fetch && (args.size() != 2 ||
                   (sub != u"lookup" && sub != u"type" && sub != u"airline" && sub != u"airport"))) {
        err << kUsage;
        return kExitUsage;
    }
    const Paths paths = Paths::resolve();
    auto db = ac::AircraftDatabase::open(ac::AircraftDatabase::defaultFile(paths.data),
                                         ac::AircraftDatabase::defaultAirlinesFile(paths.data));
    if (!db)
        return failed(err, db.error());
    if (fetch)
        return fetchTar1090(*db, paths, args.mid(1), out, err);
    if (sub == u"lookup")
        return lookup(*db, args[1], out, err);
    if (sub == u"type")
        return type(*db, args[1], out, err);
    if (sub == u"airline")
        return airline(*db, args[1], out, err);
    return airport(*db, args[1], out, err);
}

} // namespace jetsked::cli
