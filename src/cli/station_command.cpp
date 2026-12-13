// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// `jetsked-cli station`: the local station and QRV database.

#include "jetsked/core/band.h"
#include "jetsked/core/paths.h"
#include "jetsked/elevation/model.h"
#include "jetsked/stations/station_db.h"
#include "jetsked/stations/station_site.h"

#include <QDateTime>
#include <QTimeZone>

#include <chrono>
#include <cmath>
#include <optional>

#include "commands.h"
#include "elevation_context.h"

namespace jetsked::cli {

namespace {

namespace st = jetsked::stations;

QString fixed(double v, int decimals)
{
    return QString::number(v, 'f', decimals); // C locale
}

QString str(const std::string &s)
{
    return QString::fromStdString(s);
}

QString source(st::GeoSource s)
{
    switch (s) {
    case st::GeoSource::FromLoc: return QStringLiteral("locator");
    case st::GeoSource::FromUser: return QStringLiteral("user");
    case st::GeoSource::FromBest: return QStringLiteral("best case");
    case st::GeoSource::Unknown: break;
    }
    return QStringLiteral("unknown");
}

QString utc(st::Timestamp t)
{
    return QDateTime::fromSecsSinceEpoch(t.time_since_epoch().count(), QTimeZone::UTC).toString(Qt::ISODate);
}

std::optional<Band> bandArg(const QString &text)
{
    const std::string s = text.trimmed().toStdString();
    if (const Band b = bands::parseLabel(s); b != Band::None && b != Band::All)
        return b;
    if (const auto b = bands::parseEnumName(s); b && *b != Band::None && *b != Band::All)
        return b;
    if (const auto mhz = number(text))
        for (const Band b : bands::kAll)
            if (std::abs(bands::toMHz(b) - *mhz) <= 0.01 * bands::toMHz(b))
                return b;
    return std::nullopt;
}

void printQrv(QTextStream &out, const st::Qrv &q, bool stored)
{
    out << "  " << qSetFieldWidth(6) << Qt::left << QString::fromLatin1(bands::label(q.band))
        << qSetFieldWidth(0) << Qt::right << "  antenna " << fixed(q.antenna_height_m, 1) << " m  gain "
        << fixed(q.antenna_gain_dbi, 1) << " dBi  power " << fixed(q.power_w, 2) << " W"
        << (stored ? "" : "  (default)") << '\n';
}

st::Timestamp now()
{
    return std::chrono::time_point_cast<std::chrono::seconds>(std::chrono::system_clock::now());
}

const QLatin1StringView kUsage{
    "usage: jetsked-cli station set CALL --loc POS [--band BAND --height M --gain DBI --power W]\n"
    "       jetsked-cli station get CALL [--loc LOC] [--band BAND] [--elevation] [--model M]\n"
    "       jetsked-cli station list\n"
    "       jetsked-cli station delete CALL [--loc LOC]\n"
    "  POS is a locator (JO50vs) or LAT,LON. --height is the antenna height above ground.\n"
    "  --elevation looks up the ground elevation in the downloaded tiles.\n"};

int usage(QTextStream &err)
{
    err << kUsage;
    return kExitUsage;
}

int failed(QTextStream &err, const Error &e, int code = kExitData)
{
    err << "jetsked-cli station: " << e.message << '\n';
    return code;
}

int set(st::StationDatabase &db, const QStringList &a, QTextStream &out, QTextStream &err)
{
    if (a.isEmpty())
        return usage(err);
    QString pos;
    std::optional<Band> band;
    std::optional<double> height;
    std::optional<double> gain;
    std::optional<double> power;
    if (a.size() % 2 == 0)
        return usage(err);
    for (qsizetype i = 1; i + 1 < a.size(); i += 2) {
        const QString &k = a[i];
        const QString &v = a[i + 1];
        const auto n = number(v);
        if (k == u"--loc")
            pos = v;
        else if (k == u"--band" && bandArg(v))
            band = bandArg(v);
        else if (k == u"--height" && n && *n >= 0)
            height = n;
        else if (k == u"--gain" && n)
            gain = n;
        else if (k == u"--power" && n && *n >= 0)
            power = n;
        else
            return usage(err);
    }
    if (pos.isEmpty() || ((height || gain || power) && !band))
        return usage(err);
    // A locator keeps its text (as upstream); LAT,LON becomes a 6-character square.
    std::optional<st::Location> l;
    if (pos.contains(u',')) {
        const auto p = parsePoint(pos);
        if (p)
            l = st::locationFromPosition(a[0].toStdString(), *p, now());
    } else {
        l = st::locationFromLoc(a[0].toStdString(), pos.toStdString(), now());
    }
    if (!l) {
        err << "jetsked-cli station: invalid callsign or position\n";
        return kExitUsage;
    }
    if (auto ok = db.put(*l); !ok)
        return failed(err, ok.error());
    if (band) {
        auto q = db.qrvOrDefault(l->call, l->loc, *band);
        if (!q)
            return failed(err, q.error());
        st::Qrv qrv = *q;
        qrv.call = l->call;
        qrv.loc = l->loc;
        if (height)
            qrv.antenna_height_m = *height;
        if (gain)
            qrv.antenna_gain_dbi = *gain;
        if (power)
            qrv.power_w = *power;
        qrv.last_updated = now();
        if (auto ok = db.putQrv(qrv); !ok)
            return failed(err, ok.error(), kExitUsage);
    }
    out << "saved " << str(l->call) << " at " << str(l->loc) << '\n';
    return kExitOk;
}

int get(const st::StationDatabase &db, const QStringList &args, const QStringList &a, QTextStream &out,
        QTextStream &err)
{
    if (a.isEmpty())
        return usage(err);
    QString loc;
    std::optional<Band> band;
    bool elevation = false;
    for (qsizetype i = 1; i < a.size(); ++i) {
        if (a[i] == u"--elevation")
            elevation = true;
        else if (a[i] == u"--loc" && i + 1 < a.size())
            loc = a[++i];
        else if (a[i] == u"--band" && i + 1 < a.size()) {
            band = bandArg(a[++i]);
            if (!band)
                return usage(err);
        } else
            return usage(err);
    }
    const std::string call = a[0].toStdString();
    auto found = loc.isEmpty() ? db.find(call) : db.find(call, loc.toStdString());
    if (!found)
        return failed(err, found.error());
    if (!*found) {
        err << "jetsked-cli station: " << a[0].trimmed().toUpper() << " is not in the station database\n";
        return kExitData;
    }
    const st::Location &l = **found;
    out << "call:      " << str(l.call) << '\n'
        << "locator:   " << str(l.loc) << '\n'
        << "position:  " << fixed(l.position.lat_deg, 6) << ' ' << fixed(l.position.lon_deg, 6) << "  ("
        << source(l.source) << ")\n"
        << "updated:   " << utc(l.last_updated) << '\n';
    int rc = kExitOk;
    if (elevation) {
        // shared --model/--mirror handling; only the elevation options are passed on
        QStringList opts;
        for (qsizetype i = 0; i + 1 < args.size(); ++i)
            if (args[i] == u"--model" || args[i] == u"--mirror")
                opts << args[i] << args[i + 1];
        const auto c = common(opts, err);
        const auto sources = c ? openSources(*c, err) : std::nullopt;
        if (!c || !sources) {
            rc = kExitData;
        } else {
            const auto site =
                st::resolveSite(l, elevation::elevationFn(*sources->source), c->settings.best_case_elevation,
                                elevation::model::defaultStepWidthM(c->model));
            out << "elevation: " << fixed(site.elevation_m, 1) << " m";
            if (site.best_case)
                out << "  best case at " << fixed(site.location.position.lat_deg, 6) << ' '
                    << fixed(site.location.position.lon_deg, 6);
            out << '\n';
            if (!site.complete) {
                err << "jetsked-cli station: tiles are missing here; run 'elevation fetch'\n";
                rc = kExitData;
            }
        }
    }
    auto stored = db.qrvs(l.call, l.loc);
    if (!stored)
        return failed(err, stored.error());
    out << "qrv:\n";
    if (band) {
        auto q = db.qrvOrDefault(l.call, l.loc, *band);
        if (!q)
            return failed(err, q.error());
        printQrv(out, *q, q->last_updated != st::Timestamp{});
    } else if (stored->empty()) {
        out << "  none stored; defaults: 10 m antenna, band-typical gain and power\n";
    } else {
        for (const st::Qrv &q : *stored)
            printQrv(out, q, true);
    }
    return rc;
}

} // namespace

int runStation(const QStringList &args, QTextStream &out, QTextStream &err)
{
    if (args.isEmpty())
        return usage(err);
    const QString &sub = args[0];
    // drop --model/--mirror, which only `get --elevation` uses
    QStringList rest;
    for (qsizetype i = 1; i < args.size(); ++i) {
        if ((args[i] == u"--model" || args[i] == u"--mirror") && i + 1 < args.size()) {
            ++i;
            continue;
        }
        rest << args[i];
    }
    const Paths paths = Paths::resolve();
    auto db = st::StationDatabase::open(st::StationDatabase::defaultFile(paths.data));
    if (!db)
        return failed(err, db.error());
    if (sub == u"set")
        return set(*db, rest, out, err);
    if (sub == u"get")
        return get(*db, args, rest, out, err);
    if (sub == u"list" && rest.isEmpty()) {
        auto all = db->all();
        if (!all)
            return failed(err, all.error());
        for (const st::Location &l : *all)
            out << str(l.call) << ',' << str(l.loc) << ',' << fixed(l.position.lat_deg, 6) << ','
                << fixed(l.position.lon_deg, 6) << ',' << utc(l.last_updated) << '\n';
        return kExitOk;
    }
    if (sub == u"delete" && (rest.size() == 1 || (rest.size() == 3 && rest[1] == u"--loc"))) {
        auto n = db->remove(rest[0].toStdString(), rest.size() == 3 ? rest[2].toStdString() : std::string{});
        if (!n)
            return failed(err, n.error());
        out << "removed " << *n << " location(s)\n";
        return *n > 0 ? kExitOk : kExitData;
    }
    return usage(err);
}

} // namespace jetsked::cli
