// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// All numbers are formatted with QString::number, which always uses the C
// locale (AGENTS.md §2).

#include "commands.h"

#include "jetsked/core/geo.h"
#include "jetsked/core/maidenhead.h"

#include <QString>
#include <QStringLiteral>

#include <optional>

namespace jetsked::cli {

namespace {

namespace mh = jetsked::maidenhead;
using geo::GeoPoint;

QString deg(double v)
{
    return QString::number(v, 'f', 6);
}

std::optional<double> parseNumber(const QString &s)
{
    bool ok = false;
    const double v = s.trimmed().toDouble(&ok); // QString::toDouble always uses the C locale
    return ok ? std::optional(v) : std::nullopt;
}

int printPosition(const GeoPoint &p, int pairs, QTextStream &out, QTextStream &err)
{
    const auto loc = mh::fromLatLon(p, true, pairs);
    if (!loc) {
        err << "jetsked-cli loc: position out of range\n";
        return kExitUsage;
    }
    out << "locator:  " << QString::fromStdString(*loc) << '\n'
        << "position: " << deg(p.lat_deg) << ' ' << deg(p.lon_deg) << '\n';
    return kExitOk;
}

} // namespace

// "JO50vs" or "54.6872,25.2797".
std::optional<GeoPoint> parsePoint(const QString &text)
{
    const QStringList parts = text.split(u',');
    if (parts.size() == 2) {
        const auto lat = parseNumber(parts[0]);
        const auto lon = parseNumber(parts[1]);
        if (!lat || !lon)
            return std::nullopt;
        const GeoPoint p{.lat_deg = *lat, .lon_deg = *lon};
        return geo::isValid(p) ? std::optional(p) : std::nullopt;
    }
    const std::string loc = text.trimmed().toStdString();
    if (!mh::isValid(loc))
        return std::nullopt;
    return mh::toLatLon(loc);
}

int runLoc(const QStringList &args, QTextStream &out, QTextStream &err)
{
    const QString usage =
        QStringLiteral("usage: jetsked-cli loc LOCATOR | LAT LON [PAIRS] | LAT,LON [PAIRS]\n");

    // A position: "LAT LON [PAIRS]" or "LAT,LON [PAIRS]".
    if (!args.isEmpty() && args[0].contains(u',')) {
        const auto p = parsePoint(args[0]);
        const auto pairs = args.size() > 1 ? parseNumber(args[1]) : std::optional(3.0);
        if (!p || !pairs || args.size() > 2) {
            err << usage;
            return kExitUsage;
        }
        return printPosition(*p, static_cast<int>(*pairs), out, err);
    }
    if (args.size() == 2 || args.size() == 3) {
        const auto lat = parseNumber(args[0]);
        const auto lon = parseNumber(args[1]);
        const auto pairs = args.size() == 3 ? parseNumber(args[2]) : std::optional(3.0);
        if (!lat || !lon || !pairs) {
            err << usage;
            return kExitUsage;
        }
        return printPosition({.lat_deg = *lat, .lon_deg = *lon}, static_cast<int>(*pairs), out, err);
    }

    // A locator.
    if (args.size() != 1) {
        err << usage;
        return kExitUsage;
    }
    const std::string text = args[0].trimmed().toStdString();
    const auto loc = mh::normalize(text, true);
    const auto c = mh::toLatLon(text);
    const auto b = mh::bounds(text);
    if (!loc || !c || !b) {
        err << "jetsked-cli loc: not a valid locator: " << args[0] << '\n';
        return kExitUsage;
    }
    out << "locator:  " << QString::fromStdString(*loc) << '\n'
        << "centre:   " << deg(c->lat_deg) << ' ' << deg(c->lon_deg) << '\n'
        << "bounds:   " << deg(b->min_lat_deg) << ' ' << deg(b->min_lon_deg) << ' ' << deg(b->max_lat_deg)
        << ' ' << deg(b->max_lon_deg) << '\n';
    return kExitOk;
}

int runQrb(const QStringList &args, QTextStream &out, QTextStream &err)
{
    if (args.size() != 2) {
        err << "usage: jetsked-cli qrb FROM TO   (each a locator or LAT,LON)\n";
        return kExitUsage;
    }
    const auto from = parsePoint(args[0]);
    const auto to = parsePoint(args[1]);
    if (!from || !to) {
        err << "jetsked-cli qrb: cannot read " << (from ? args[1] : args[0]) << '\n';
        return kExitUsage;
    }
    out << "distance: " << QString::number(geo::distanceKm(*from, *to), 'f', 1) << " km\n"
        << "bearing:  " << QString::number(geo::bearingDeg(*from, *to), 'f', 1) << " deg\n"
        << "reverse:  " << QString::number(geo::bearingDeg(*to, *from), 'f', 1) << " deg\n";
    return kExitOk;
}

} // namespace jetsked::cli
