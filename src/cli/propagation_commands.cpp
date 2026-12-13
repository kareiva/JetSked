// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// `jetsked-cli path` and `jetsked-cli horizon`.

#include "jetsked/core/band.h"
#include "jetsked/core/band_settings.h"
#include "jetsked/core/geo.h"
#include "jetsked/core/maidenhead.h"
#include "jetsked/elevation/elevation_path.h"
#include "jetsked/propagation/path_builder.h"
#include "jetsked/propagation/propagation_cache.h"
#include "jetsked/propagation/propagation_horizon.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <numbers>
#include <optional>

#include "commands.h"
#include "elevation_context.h"

namespace jetsked::cli {

namespace {

namespace el = jetsked::elevation;
namespace pr = jetsked::propagation;

constexpr double kDefaultAntennaHeightM = 10.0; // StationDatabase.QRVGetDefaultAntennaHeight
constexpr double kDefaultHorizonDistKm = 500.0; // Horizon_MaxDist

QString fixed(double v, int decimals)
{
    return QString::number(v, 'f', decimals); // C locale
}

double degrees(double rad)
{
    return rad * 180.0 / std::numbers::pi;
}

/// "144", "144M", "B144M" or "1296" (MHz).
std::optional<Band> parseBand(const QString &text)
{
    const std::string s = text.trimmed().toStdString();
    if (const Band b = bands::parseLabel(s); b != Band::None && b != Band::All)
        return b;
    if (const auto b = bands::parseEnumName(s); b && *b != Band::None && *b != Band::All)
        return b;
    if (const auto mhz = number(text)) {
        for (const Band b : bands::kAll)
            if (std::abs(bands::toMHz(b) - *mhz) <= 0.01 * bands::toMHz(b))
                return b;
    }
    return std::nullopt;
}

enum class Format : std::uint8_t { Text, Csv, Json };

/// Options of path and horizon; the positions and band are checked by the caller.
struct Options {
    QString my, dx, band, format = QStringLiteral("text");
    double height1_m = kDefaultAntennaHeightM;
    double height2_m = kDefaultAntennaHeightM;
    double dist_km = kDefaultHorizonDistKm;
    bool cache = true;
};

std::optional<Options> parseOptions(const QStringList &rest, bool horizon, QTextStream &err)
{
    Options o;
    for (qsizetype i = 0; i < rest.size(); ++i) {
        const QString &a = rest[i];
        if (a == u"--no-cache") {
            o.cache = false;
            continue;
        }
        if (i + 1 >= rest.size())
            return std::nullopt;
        const QString &v = rest[++i];
        const std::optional<double> n = number(v);
        if ((!horizon && a == u"--my") || (horizon && a == u"--loc"))
            o.my = v;
        else if (!horizon && a == u"--dx")
            o.dx = v;
        else if (a == u"--band")
            o.band = v;
        else if (a == u"--format")
            o.format = v;
        else if ((a == u"--height1" || (horizon && a == u"--height")) && n && *n >= 0)
            o.height1_m = *n;
        else if (!horizon && a == u"--height2" && n && *n >= 0)
            o.height2_m = *n;
        else if (horizon && a == u"--dist" && n && *n > 0 && *n <= 1000)
            o.dist_km = *n;
        else {
            err << "jetsked-cli: unexpected '" << a << ' ' << v << "'\n";
            return std::nullopt;
        }
    }
    return o;
}

std::optional<Format> parseFormat(const QString &f)
{
    if (f == u"text")
        return Format::Text;
    if (f == u"csv")
        return Format::Csv;
    if (f == u"json")
        return Format::Json;
    return std::nullopt;
}

std::optional<pr::PropagationCache> openCache(const Common &c, bool wanted, QTextStream &err)
{
    if (!wanted)
        return std::nullopt;
    const QString data = QString::fromStdString(c.root.parent_path().string());
    auto cache = pr::PropagationCache::open(pr::cacheFile(data, c.model));
    if (!cache) {
        err << "jetsked-cli: propagation cache unavailable (" << cache.error().message
            << "); continuing without\n";
        return std::nullopt;
    }
    return std::move(*cache);
}

QString locatorOf(const geo::GeoPoint &p)
{
    return QString::fromStdString(maidenhead::fromLatLon(p, true, 3).value_or(std::string{}));
}

} // namespace

int runPath(const QStringList &args, QTextStream &out, QTextStream &err)
{
    const QString usage =
        QStringLiteral("usage: jetsked-cli path --my POS --dx POS --band BAND [--height1 M] [--height2 M]\n"
                       "                        [--format text|csv|json] [--model M] [--no-cache]\n"
                       "  POS is a locator (JO50) or LAT,LON; BAND is 144, 432, 1296, B10G ...;\n"
                       "  heights are antenna heights above ground (default 10 m).\n");
    const auto c = common(args, err);
    if (!c)
        return kExitUsage;
    const auto o = parseOptions(c->rest, false, err);
    const auto p1 = o ? parsePoint(o->my) : std::nullopt;
    const auto p2 = o ? parsePoint(o->dx) : std::nullopt;
    const auto band = o ? parseBand(o->band) : std::nullopt;
    const auto format = o ? parseFormat(o->format) : std::nullopt;
    if (!o || !p1 || !p2 || !band || !format) {
        err << usage;
        return kExitUsage;
    }
    const auto sources = openSources(*c, err);
    if (!sources)
        return kExitData;
    const el::ElevationFn elevation = el::elevationFn(*sources->source);
    const auto g1 = elevation(*p1);
    const auto g2 = elevation(*p2);

    const BandSetting bs = defaultBandSetting(*band);
    const pr::PathRequest request{
        .ends = {.p1 = *p1,
                 .h1_m = g1.elevation_m + o->height1_m,
                 .p2 = *p2,
                 .h2_m = g2.elevation_m + o->height2_m},
        .settings = {.qrg_ghz = bands::toGHz(*band),
                     .radius_km = bs.effectiveRadiusKm(),
                     .f1_clearance = bs.f1_clearance,
                     .step_m = el::model::defaultStepWidthM(c->model)},
        .near_field_m = pr::kDefaultNearFieldM,
        .local_obstruction_rad = std::nullopt,
    };
    auto cache = openCache(*c, o->cache, err);
    auto path = pr::findOrCreatePropagationPath(cache ? &*cache : nullptr, request, elevation);
    if (!path) {
        err << "jetsked-cli path: " << path.error().message << '\n';
        return kExitData;
    }
    const bool valid = path->isValid() && g1.complete && g2.complete;
    const auto points = path->infoPoints();
    const QString model = QString::fromLatin1(el::model::name(c->model));
    const QString bandLabel = QString::fromLatin1(bands::label(*band));

    if (*format == Format::Json) {
        QJsonArray profile;
        for (const pr::InfoPoint &p : points)
            profile.append(QJsonObject{{"dist_km", p.dist_km},
                                       {"lat", p.position.lat_deg},
                                       {"lon", p.position.lon_deg},
                                       {"min_h1_m", p.h1_m},
                                       {"min_h2_m", p.h2_m},
                                       {"min_h_m", std::max(p.h1_m, p.h2_m)},
                                       {"f1_m", p.f1_m}});
        const QJsonObject doc{
            {"my", QJsonObject{{"lat", p1->lat_deg}, {"lon", p1->lon_deg}, {"h_m", request.ends.h1_m}}},
            {"dx", QJsonObject{{"lat", p2->lat_deg}, {"lon", p2->lon_deg}, {"h_m", request.ends.h2_m}}},
            {"band", bandLabel},
            {"model", model},
            {"k_factor", bs.k_factor},
            {"f1_clearance", bs.f1_clearance},
            {"step_m", request.settings.step_m},
            {"distance_km", path->distanceKm()},
            {"bearing12_deg", path->bearing12Deg()},
            {"bearing21_deg", path->bearing21Deg()},
            {"eps1_min_deg", degrees(path->epsilonMin().eps1_min_rad)},
            {"eps2_min_deg", degrees(path->epsilonMin().eps2_min_rad)},
            {"valid", valid},
            {"profile", profile}};
        out << QJsonDocument(doc).toJson(QJsonDocument::Indented);
    } else if (*format == Format::Csv) {
        out << "dist_km,lat,lon,min_h1_m,min_h2_m,min_h_m,f1_m\n";
        for (const pr::InfoPoint &p : points)
            out << fixed(p.dist_km, 3) << ',' << fixed(p.position.lat_deg, 6) << ','
                << fixed(p.position.lon_deg, 6) << ',' << fixed(p.h1_m, 1) << ',' << fixed(p.h2_m, 1) << ','
                << fixed(std::max(p.h1_m, p.h2_m), 1) << ',' << fixed(p.f1_m, 1) << '\n';
    } else {
        out << "my:        " << locatorOf(*p1) << "  " << fixed(p1->lat_deg, 6) << ' '
            << fixed(p1->lon_deg, 6) << "  h " << fixed(request.ends.h1_m, 1) << " m\n"
            << "dx:        " << locatorOf(*p2) << "  " << fixed(p2->lat_deg, 6) << ' '
            << fixed(p2->lon_deg, 6) << "  h " << fixed(request.ends.h2_m, 1) << " m\n"
            << "distance:  " << fixed(path->distanceKm(), 1) << " km  bearing "
            << fixed(path->bearing12Deg(), 1) << " deg  reverse " << fixed(path->bearing21Deg(), 1)
            << " deg\n"
            << "band:      " << bandLabel << "  k " << fixed(bs.k_factor, 2) << "  F1 clearance "
            << fixed(bs.f1_clearance, 2) << '\n'
            << "model:     " << model << "  step " << fixed(request.settings.step_m, 0) << " m\n"
            << "eps1 min:  " << fixed(degrees(path->epsilonMin().eps1_min_rad), 3) << " deg\n"
            << "eps2 min:  " << fixed(degrees(path->epsilonMin().eps2_min_rad), 3) << " deg\n"
            << "valid:     " << (valid ? "yes" : "no") << '\n'
            << "\n  dist_km   min_H_m  (h1_m / h2_m)\n";
        for (const pr::InfoPoint &p : points)
            out << qSetFieldWidth(9) << fixed(p.dist_km, 1) << qSetFieldWidth(10)
                << fixed(std::max(p.h1_m, p.h2_m), 0) << qSetFieldWidth(0) << "  (" << fixed(p.h1_m, 0)
                << " / " << fixed(p.h2_m, 0) << ")\n";
    }
    if (!valid) {
        err << "jetsked-cli path: tiles along the path are not downloaded; run 'elevation fetch'\n";
        return kExitData;
    }
    return kExitOk;
}

int runHorizon(const QStringList &args, QTextStream &out, QTextStream &err)
{
    const QString usage =
        QStringLiteral("usage: jetsked-cli horizon --loc POS --band BAND [--height M] [--dist KM]\n"
                       "                           [--format text|csv|json] [--model M] [--no-cache]\n"
                       "  POS is a locator or LAT,LON; --height is the antenna height above ground\n"
                       "  (default 10 m); --dist the horizon radius (default 500 km).\n");
    const auto c = common(args, err);
    if (!c)
        return kExitUsage;
    const auto o = parseOptions(c->rest, true, err);
    const auto p = o ? parsePoint(o->my) : std::nullopt;
    const auto band = o ? parseBand(o->band) : std::nullopt;
    const auto format = o ? parseFormat(o->format) : std::nullopt;
    if (!o || !p || !band || !format) {
        err << usage;
        return kExitUsage;
    }
    const auto sources = openSources(*c, err);
    if (!sources)
        return kExitData;
    const el::ElevationFn elevation = el::elevationFn(*sources->source);
    const auto ground = elevation(*p);
    const BandSetting bs = defaultBandSetting(*band);
    const pr::HorizonRequest request{
        .key = {.position = *p,
                .h_m = ground.elevation_m + o->height1_m,
                .dist_km = o->dist_km,
                .qrg_ghz = bands::toGHz(*band),
                .radius_km = bs.effectiveRadiusKm(),
                .f1_clearance = bs.f1_clearance,
                .step_m = el::model::defaultStepWidthM(c->model)},
        .near_field_m = pr::kDefaultNearFieldM,
    };
    auto cache = openCache(*c, o->cache, err);
    auto horizon = pr::findOrCreatePropagationHorizon(
        cache ? &*cache : nullptr, request, elevation, {}, [&](int bearing, const pr::HorizonPoint &) {
            if (bearing % 10 == 9)
                err << "\r" << bearing + 1 << "/360 deg" << Qt::flush;
        });
    err << '\r' << Qt::flush;
    if (!horizon) {
        err << "jetsked-cli horizon: " << horizon.error().message << '\n';
        return kExitData;
    }
    const bool valid = horizon->isValid() && ground.complete;
    const auto &pts = horizon->points();

    if (*format == Format::Json) {
        QJsonArray arr;
        for (int b = 0; b < pr::PropagationHorizon::kBearings; ++b) {
            const auto &hp = pts[static_cast<std::size_t>(b)];
            arr.append(QJsonObject{{"bearing_deg", b},
                                   {"eps_min_deg", degrees(hp.eps_min_rad)},
                                   {"dist_km", hp.dist_km},
                                   {"elv_m", hp.elv_m}});
        }
        const QJsonObject doc{{"lat", p->lat_deg},
                              {"lon", p->lon_deg},
                              {"h_m", request.key.h_m},
                              {"band", QString::fromLatin1(bands::label(*band))},
                              {"model", QString::fromLatin1(el::model::name(c->model))},
                              {"dist_km", o->dist_km},
                              {"valid", valid},
                              {"horizon", arr}};
        out << QJsonDocument(doc).toJson(QJsonDocument::Indented);
    } else {
        if (*format == Format::Text)
            out << "location:  " << locatorOf(*p) << "  " << fixed(p->lat_deg, 6) << ' '
                << fixed(p->lon_deg, 6) << "  h " << fixed(request.key.h_m, 1) << " m\n"
                << "band:      " << QString::fromLatin1(bands::label(*band)) << "  k "
                << fixed(bs.k_factor, 2) << "  F1 clearance " << fixed(bs.f1_clearance, 2) << '\n'
                << "model:     " << QString::fromLatin1(el::model::name(c->model)) << "  radius "
                << fixed(o->dist_km, 0) << " km\n"
                << "valid:     " << (valid ? "yes" : "no") << "\n\n";
        out << "bearing_deg,eps_min_deg,dist_km,elv_m\n";
        for (int b = 0; b < pr::PropagationHorizon::kBearings; ++b) {
            const auto &hp = pts[static_cast<std::size_t>(b)];
            out << b << ',' << fixed(degrees(hp.eps_min_rad), 3) << ',' << fixed(hp.dist_km, 3) << ','
                << fixed(hp.elv_m, 1) << '\n';
        }
    }
    if (!valid) {
        err << "jetsked-cli horizon: tiles around the station are not downloaded; run 'elevation fetch'\n";
        return kExitData;
    }
    return kExitOk;
}

} // namespace jetsked::cli
