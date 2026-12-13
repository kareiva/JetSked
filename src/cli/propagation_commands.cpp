// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// `jetsked-cli path` and `jetsked-cli horizon`.

#include "jetsked/aircraft/nearest_planes.h"
#include "jetsked/aircraft/plane_cache.h"
#include "jetsked/aircraft/plane_checker.h"
#include "jetsked/aircraft/position_db.h"
#include "jetsked/core/band.h"
#include "jetsked/core/band_settings.h"
#include "jetsked/core/geo.h"
#include "jetsked/core/maidenhead.h"
#include "jetsked/core/paths.h"
#include "jetsked/elevation/elevation_path.h"
#include "jetsked/planefeeds/feed_runner.h"
#include "jetsked/planefeeds/readsb_feed.h"
#include "jetsked/propagation/path_builder.h"
#include "jetsked/propagation/propagation_cache.h"
#include "jetsked/propagation/propagation_horizon.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <QTimeZone>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <expected>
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

enum class Mode : std::uint8_t { Path, Horizon, Nearest };

/// Options of path, horizon and nearest; the positions and band are checked by the caller.
struct Options {
    QString my, dx, band, format = QStringLiteral("text");
    double height1_m = kDefaultAntennaHeightM;
    double height2_m = kDefaultAntennaHeightM;
    double dist_km = kDefaultHorizonDistKm;
    bool cache = true;
    // nearest
    QString feed;
    int watch_s = 0;
    bool all = false;
    bool record = false;
};

std::optional<Options> parseOptions(const QStringList &rest, Mode mode, QTextStream &err)
{
    const bool horizon = mode == Mode::Horizon;
    const bool nearest = mode == Mode::Nearest;
    Options o;
    for (qsizetype i = 0; i < rest.size(); ++i) {
        const QString &a = rest[i];
        if (a == u"--no-cache") {
            o.cache = false;
            continue;
        }
        if (nearest && (a == u"--all" || a == u"--record")) {
            (a == u"--all" ? o.all : o.record) = true;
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
        else if (nearest && a == u"--feed")
            o.feed = v;
        else if (nearest && a == u"--watch" && n && *n >= 1 && *n <= 3600)
            o.watch_s = static_cast<int>(*n);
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

/// Everything path and nearest share: options, terrain, the propagation path.
struct PathSetup {
    Common c;
    Options o;
    Band band;
    Format format;
    BandSetting bs;
    pr::PathRequest request;
    pr::PropagationPath path;
    bool valid;
};

/// Parse the options and build the path; on failure the exit code (after
/// printing why).
std::expected<PathSetup, int> preparePath(const QStringList &args, Mode mode, const QString &usage,
                                          QTextStream &err)
{
    const auto c = common(args, err);
    if (!c)
        return std::unexpected(kExitUsage);
    const auto o = parseOptions(c->rest, mode, err);
    const auto p1 = o ? parsePoint(o->my) : std::nullopt;
    const auto p2 = o ? parsePoint(o->dx) : std::nullopt;
    const auto band = o ? parseBand(o->band) : std::nullopt;
    const auto format = o ? parseFormat(o->format) : std::nullopt;
    if (!o || !p1 || !p2 || !band || !format || (mode == Mode::Nearest && o->feed.isEmpty())) {
        err << usage;
        return std::unexpected(kExitUsage);
    }
    const auto sources = openSources(*c, err);
    if (!sources)
        return std::unexpected(kExitData);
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
        err << "jetsked-cli: " << path.error().message << '\n';
        return std::unexpected(kExitData);
    }
    return PathSetup{.c = *c,
                     .o = *o,
                     .band = *band,
                     .format = *format,
                     .bs = bs,
                     .request = request,
                     .path = *path,
                     .valid = path->isValid() && g1.complete && g2.complete};
}

} // namespace

int runPath(const QStringList &args, QTextStream &out, QTextStream &err)
{
    const QString usage =
        QStringLiteral("usage: jetsked-cli path --my POS --dx POS --band BAND [--height1 M] [--height2 M]\n"
                       "                        [--format text|csv|json] [--model M] [--no-cache]\n"
                       "  POS is a locator (JO50) or LAT,LON; BAND is 144, 432, 1296, B10G ...;\n"
                       "  heights are antenna heights above ground (default 10 m).\n");
    const auto prepared = preparePath(args, Mode::Path, usage, err);
    if (!prepared)
        return prepared.error();
    const PathSetup &ps = *prepared;
    const auto &c = ps.c;
    const auto &band = ps.band;
    const auto &format = ps.format;
    const auto &request = ps.request;
    const BandSetting &bs = ps.bs;
    const auto *p1 = &request.ends.p1;
    const auto *p2 = &request.ends.p2;
    const auto &path = ps.path;
    const bool valid = ps.valid;
    const auto points = path.infoPoints();
    const QString model = QString::fromLatin1(el::model::name(c.model));
    const QString bandLabel = QString::fromLatin1(bands::label(band));

    if (format == Format::Json) {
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
            {"distance_km", path.distanceKm()},
            {"bearing12_deg", path.bearing12Deg()},
            {"bearing21_deg", path.bearing21Deg()},
            {"eps1_min_deg", degrees(path.epsilonMin().eps1_min_rad)},
            {"eps2_min_deg", degrees(path.epsilonMin().eps2_min_rad)},
            {"valid", valid},
            {"profile", profile}};
        out << QJsonDocument(doc).toJson(QJsonDocument::Indented);
    } else if (format == Format::Csv) {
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
            << "distance:  " << fixed(path.distanceKm(), 1) << " km  bearing "
            << fixed(path.bearing12Deg(), 1) << " deg  reverse " << fixed(path.bearing21Deg(), 1) << " deg\n"
            << "band:      " << bandLabel << "  k " << fixed(bs.k_factor, 2) << "  F1 clearance "
            << fixed(bs.f1_clearance, 2) << '\n'
            << "model:     " << model << "  step " << fixed(request.settings.step_m, 0) << " m\n"
            << "eps1 min:  " << fixed(degrees(path.epsilonMin().eps1_min_rad), 3) << " deg\n"
            << "eps2 min:  " << fixed(degrees(path.epsilonMin().eps2_min_rad), 3) << " deg\n"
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
    const auto o = parseOptions(c->rest, Mode::Horizon, err);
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

namespace {

/// "readsb=URL" (or a bare URL) → a feed. nullopt: unknown type.
std::unique_ptr<planefeeds::IPlaneFeed> makeFeed(const QString &spec)
{
    const qsizetype eq = spec.indexOf(u'=');
    const QString type = eq > 0 ? spec.left(eq) : QStringLiteral("readsb");
    const QUrl url(eq > 0 ? spec.mid(eq + 1) : spec);
    if ((type == u"readsb" || type == u"dump1090" || type == u"tar1090") && url.isValid() &&
        (url.scheme() == u"http" || url.scheme() == u"https"))
        return std::make_unique<planefeeds::ReadsbFeed>(url);
    return nullptr;
}

QString deg(double rad)
{
    return fixed(rad * 180.0 / std::numbers::pi, 1);
}

void printNearest(QTextStream &out, Format format, const std::vector<aircraft::NearestPlane> &planes,
                  std::chrono::system_clock::time_point at)
{
    const QString utc =
        QDateTime::fromSecsSinceEpoch(
            std::chrono::duration_cast<std::chrono::seconds>(at.time_since_epoch()).count(), QTimeZone::UTC)
            .toString(Qt::ISODate);
    const auto name = [](const PlaneInfo &p) {
        return QString::fromStdString(p.call.empty() ? p.hex : p.call);
    };
    if (format == Format::Json) {
        QJsonArray arr;
        for (const auto &n : planes) {
            QJsonObject o{{"call", QString::fromStdString(n.plane.call)},
                          {"hex", QString::fromStdString(n.plane.hex)},
                          {"category", QString(QLatin1Char(planecategory::shortLabel(n.plane.category)))},
                          {"lat", n.plane.position.lat_deg},
                          {"lon", n.plane.position.lon_deg},
                          {"alt_m", n.plane.alt_m},
                          {"track_deg", n.plane.track_deg},
                          {"speed_mps", n.plane.speed_mps},
                          {"potential", n.potential}};
            if (n.crossing) {
                o.insert(QStringLiteral("crossing"),
                         QJsonObject{{"lat", n.crossing->lat_deg}, {"lon", n.crossing->lon_deg}});
                o.insert(QStringLiteral("qrb_km"), n.qrb_km);
                o.insert(QStringLiteral("min_h_m"), n.min_h_m);
                o.insert(QStringLiteral("alt_diff_m"), n.alt_diff_m);
                o.insert(QStringLiteral("eps1_deg"), n.eps1_rad * 180.0 / std::numbers::pi);
                o.insert(QStringLiteral("eps2_deg"), n.eps2_rad * 180.0 / std::numbers::pi);
                o.insert(QStringLiteral("squint_deg"), n.squint_rad * 180.0 / std::numbers::pi);
            }
            if (n.minutes)
                o.insert(QStringLiteral("minutes"), *n.minutes);
            arr.append(o);
        }
        out << QJsonDocument(QJsonObject{{"utc", utc}, {"planes", arr}}).toJson(QJsonDocument::Indented);
        return;
    }
    if (format == Format::Csv) {
        out << "utc,call,hex,category,alt_m,qrb_km,min_h_m,potential,minutes,eps1_deg,eps2_deg,squint_deg\n";
        for (const auto &n : planes)
            out << utc << ',' << QString::fromStdString(n.plane.call) << ','
                << QString::fromStdString(n.plane.hex) << ',' << planecategory::shortLabel(n.plane.category)
                << ',' << fixed(n.plane.alt_m, 0) << ',' << fixed(n.qrb_km, 1) << ',' << fixed(n.min_h_m, 0)
                << ',' << n.potential << ',' << (n.minutes ? QString::number(*n.minutes) : QString()) << ','
                << deg(n.eps1_rad) << ',' << deg(n.eps2_rad) << ',' << deg(n.squint_rad) << '\n';
        return;
    }
    out << utc << "  " << planes.size() << " plane(s)\n";
    if (planes.empty())
        return;
    out << "call      cat   alt_m  qrb_km  min_h_m  pot  mins  eps1  eps2  squint\n";
    for (const auto &n : planes)
        out << qSetFieldWidth(8) << Qt::left << name(n.plane) << qSetFieldWidth(0) << Qt::right << "  "
            << planecategory::shortLabel(n.plane.category) << qSetFieldWidth(8) << fixed(n.plane.alt_m, 0)
            << fixed(n.qrb_km, 1) << qSetFieldWidth(9) << fixed(n.min_h_m, 0) << qSetFieldWidth(5)
            << n.potential << qSetFieldWidth(6)
            << (n.minutes ? QString::number(*n.minutes) : QStringLiteral("-")) << deg(n.eps1_rad)
            << deg(n.eps2_rad) << qSetFieldWidth(8) << deg(n.squint_rad) << qSetFieldWidth(0) << '\n';
}

} // namespace

int runNearest(const QStringList &args, QTextStream &out, QTextStream &err)
{
    const QString usage = QStringLiteral(
        "usage: jetsked-cli nearest --my POS --dx POS --band BAND --feed readsb=URL\n"
        "                           [--height1 M] [--height2 M] [--watch SECONDS] [--all] [--record]\n"
        "                           [--format text|csv|json] [--model M] [--no-cache]\n"
        "  URL is your receiver: http://host/dump1090, http://host:8080 (readsb),\n"
        "  http://host/tar1090, or the full .../data/aircraft.json URL.\n"
        "  Lists planes that can reflect between the stations (potential > 0, or\n"
        "  every plane in range with --all). --watch repeats every SECONDS until\n"
        "  interrupted; --record also stores the positions in positions.db3.\n");
    const auto prepared = preparePath(args, Mode::Nearest, usage, err);
    if (!prepared)
        return prepared.error();
    const PathSetup &ps = *prepared;
    auto feed = makeFeed(ps.o.feed);
    if (!feed) {
        err << "jetsked-cli nearest: unsupported feed '" << ps.o.feed << "'; use readsb=http://...\n";
        return kExitUsage;
    }
    if (!ps.valid)
        err << "jetsked-cli nearest: tiles along the path are missing; min_H is incomplete\n";
    std::optional<aircraft::PositionDatabase> positions;
    if (ps.o.record) {
        auto db =
            aircraft::PositionDatabase::open(aircraft::PositionDatabase::defaultFile(Paths::resolve().data));
        if (!db) {
            err << "jetsked-cli nearest: " << db.error().message << '\n';
            return kExitData;
        }
        positions = std::move(*db);
    }

    aircraft::PlaneCache cache;
    planefeeds::FeedRunner runner(std::move(feed), cache);
    const planefeeds::FeedArgs fargs{
        .area = {},
        .my = ps.request.ends.p1,
        .min_alt_m = 0.0,
        .max_alt_m = aircraft::kMaxAltitudeM,
    };
    const aircraft::NearestParams params{.max_radius_km = 0.0,
                                         .max_dist_km = ps.bs.max_distance_km,
                                         .max_alt_m = 12'200.0,
                                         .max_delta_m = 1'000.0};
    if (ps.format == Format::Text)
        out << "path: " << fixed(ps.path.distanceKm(), 1) << " km, bearing "
            << fixed(ps.path.bearing12Deg(), 1) << " deg, " << QString::fromLatin1(bands::label(ps.band))
            << ", feed " << ps.o.feed.section(u'=', -1) << '\n';
    for (;;) {
        const auto status = runner.pollOnce(fargs);
        if (!status.error.isEmpty()) {
            err << "jetsked-cli nearest: " << status.error << '\n';
            if (ps.o.watch_s == 0)
                return kExitData;
        }
        const auto now = std::chrono::system_clock::now();
        const auto planes = cache.getAll(now);
        if (positions) {
            if (auto n = positions->record(planes); !n)
                err << "jetsked-cli nearest: " << n.error().message << '\n';
        }
        auto scored = aircraft::nearestPlanes(now, ps.path, planes, params);
        if (!ps.o.all)
            std::erase_if(scored, [](const aircraft::NearestPlane &n) { return n.potential <= 0; });
        std::ranges::sort(scored, [](const aircraft::NearestPlane &a, const aircraft::NearestPlane &b) {
            if (a.potential != b.potential)
                return a.potential > b.potential;
            return a.minutes.value_or(INT32_MAX) < b.minutes.value_or(INT32_MAX);
        });
        printNearest(out, ps.format, scored, now);
        out.flush();
        if (ps.o.watch_s == 0)
            break;
        const auto wait = std::max(std::chrono::seconds{ps.o.watch_s}, status.next_poll);
        cache.removeOlderThan(now - aircraft::PlaneCache::kDefaultTtl);
        QThread::sleep(wait);
    }
    return ps.valid ? kExitOk : kExitData;
}

} // namespace jetsked::cli
