// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// `jetsked-cli elevation fetch|at|path`.

#include "jetsked/core/paths.h"
#include "jetsked/core/settings.h"
#include "jetsked/elevation/downloader.h"
#include "jetsked/elevation/elevation_path.h"
#include "jetsked/elevation/tile_store.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include <cmath>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include "commands.h"

namespace jetsked::cli {

namespace {

namespace el = jetsked::elevation;

struct Common {
    Settings settings;
    std::filesystem::path root; ///< .../jetsked/elevation
    el::Model model = el::Model::Glo90;
    QStringList rest; ///< arguments left after the shared options
};

/// Parse --model and --mirror and load the settings. nullopt: an error was printed.
std::optional<Common> common(const QStringList &args, QTextStream &err)
{
    const Paths paths = Paths::resolve();
    auto settings = Settings::load(paths.settingsFile());
    if (!settings) {
        err << "jetsked-cli: " << settings.error().message << '\n';
        return std::nullopt;
    }
    Common c{.settings = *settings,
             .root = std::filesystem::path(paths.data.toStdString()) / "elevation",
             .model = el::Model::Glo90,
             .rest = {}};
    QString model = settings->elevation_model;
    for (qsizetype i = 0; i < args.size(); ++i) {
        if ((args[i] == u"--model" || args[i] == u"--mirror") && i + 1 < args.size()) {
            (args[i] == u"--model" ? model : c.settings.elevation_mirror_url) = args[i + 1];
            ++i;
        } else {
            c.rest << args[i];
        }
    }
    const auto m = el::model::parse(model.toStdString());
    if (!m) {
        err << "jetsked-cli elevation: unknown model '" << model << "' (globe, glo90, glo30)\n";
        return std::nullopt;
    }
    c.model = *m;
    const QUrl mirror(c.settings.elevation_mirror_url);
    if (!mirror.isValid() || mirror.scheme() != u"https") {
        err << "jetsked-cli elevation: the mirror must be an https URL\n";
        return std::nullopt;
    }
    return c;
}

std::optional<double> number(const QString &s)
{
    bool ok = false;
    const double v = s.toDouble(&ok); // QString::toDouble always uses the C locale
    return ok ? std::optional(v) : std::nullopt;
}

int fetch(const Common &c, QTextStream &out, QTextStream &err)
{
    if (c.rest.size() != 2 || c.rest[0] != u"--bbox") {
        err << "usage: jetsked-cli elevation fetch --bbox SOUTH,WEST,NORTH,EAST [--model M] [--mirror URL]\n";
        return kExitUsage;
    }
    const QStringList parts = c.rest[1].split(u',');
    std::vector<double> v;
    for (const QString &p : parts)
        if (const auto d = number(p))
            v.push_back(*d);
    if (parts.size() != 4 || v.size() != 4 || v[0] > v[2] || v[0] < -90 || v[2] > 90 || v[1] < -180 ||
        v[1] > 180 || v[3] < -180 || v[3] > 180) {
        err << "jetsked-cli elevation: invalid --bbox '" << c.rest[1] << "'\n";
        return kExitUsage;
    }
    const el::Downloader dl(QUrl(c.settings.elevation_mirror_url), c.root);
    auto r = dl.fetch(
        c.model,
        geo::GeoRect{.min_lat_deg = v[0], .min_lon_deg = v[1], .max_lat_deg = v[2], .max_lon_deg = v[3]}, {},
        [&](std::size_t done, std::size_t total) {
            err << "\r" << done << '/' << total << " tiles" << Qt::flush;
        });
    err << '\n';
    if (!r) {
        err << "jetsked-cli elevation: " << r.error().message << '\n';
        return kExitData;
    }
    out << "model:      " << QString::fromLatin1(el::model::name(c.model)) << '\n'
        << "tiles:      " << r->requested << " in box, " << r->published << " with land\n"
        << "downloaded: " << r->downloaded << " ("
        << QString::number(static_cast<double>(r->bytes) / 1e6, 'f', 1) << " MB)\n"
        << "up to date: " << r->up_to_date << '\n'
        << "removed:    " << r->removed << '\n';
    for (const QString &f : r->failures)
        err << "failed: " << f << '\n';
    return r->failures.empty() ? kExitOk : kExitData;
}

/// The stores of the selected model and its fallback, read from the local
/// manifests. nullopt: the selected model has no data yet (an error was printed).
struct Sources {
    std::vector<std::unique_ptr<el::TileStore>> stores;
    std::unique_ptr<el::ElevationSource> source;
};

std::optional<Sources> openSources(const Common &c, QTextStream &err)
{
    // glo30 falls back to glo90 (docs/elevation-format.md).
    std::vector<el::Model> chain{c.model};
    if (c.model == el::Model::Glo30)
        chain.push_back(el::Model::Glo90);
    const el::Downloader dl(QUrl(c.settings.elevation_mirror_url), c.root);
    Sources out;
    std::vector<const el::TileStore *> ptrs;
    for (const el::Model m : chain) {
        auto manifest = dl.localManifest(m);
        if (!manifest) {
            if (m != c.model)
                continue; // the fallback model is optional
            err << "jetsked-cli elevation: no " << QString::fromLatin1(el::model::name(m))
                << " data yet; run 'jetsked-cli elevation fetch --bbox ...' first\n";
            return std::nullopt;
        }
        std::set<el::TileKey> keys;
        for (const auto &[k, t] : manifest->tiles)
            keys.insert(k);
        auto store = std::make_unique<el::TileStore>(c.root / el::model::name(m), m);
        store->setPublishedTiles(std::move(keys));
        ptrs.push_back(store.get());
        out.stores.push_back(std::move(store));
    }
    out.source = std::make_unique<el::ElevationSource>(ptrs);
    return out;
}

int at(const Common &c, QTextStream &out, QTextStream &err)
{
    QStringList pos = c.rest;
    if (pos.size() == 1)
        pos = pos[0].split(u',');
    const auto lat = pos.size() == 2 ? number(pos[0]) : std::nullopt;
    const auto lon = pos.size() == 2 ? number(pos[1]) : std::nullopt;
    if (!lat || !lon || !geo::isValid(geo::GeoPoint{.lat_deg = *lat, .lon_deg = *lon})) {
        err << "usage: jetsked-cli elevation at LAT LON [--model M]\n";
        return kExitUsage;
    }
    const auto sources = openSources(c, err);
    if (!sources)
        return kExitData;
    const auto s = sources->source->elevationAt(geo::GeoPoint{.lat_deg = *lat, .lon_deg = *lon});
    out << "elevation: " << QString::number(s.elevation_m, 'f', 1) << " m\n"
        << "model:     " << QString::fromLatin1(el::model::name(c.model)) << '\n';
    if (!s.complete) {
        err << "jetsked-cli elevation: a tile here is not downloaded or is damaged; run 'elevation fetch'\n";
        return kExitData;
    }
    return kExitOk;
}

QString fixed(double v, int decimals)
{
    return QString::number(v, 'f', decimals); // always the C locale
}

void printPathText(const el::ElevationPath &ep, const Common &c, QTextStream &out)
{
    out << "from:      " << fixed(ep.p1.lat_deg, 6) << ' ' << fixed(ep.p1.lon_deg, 6) << '\n'
        << "to:        " << fixed(ep.p2.lat_deg, 6) << ' ' << fixed(ep.p2.lon_deg, 6) << '\n'
        << "distance:  " << fixed(ep.distanceKm(), 3) << " km\n"
        << "bearing:   " << fixed(ep.bearing12Deg(), 1) << " deg\n"
        << "reverse:   " << fixed(ep.bearing21Deg(), 1) << " deg\n"
        << "model:     " << QString::fromLatin1(el::model::name(c.model)) << '\n'
        << "step:      " << fixed(ep.step_width_m, 0) << " m\n"
        << "samples:   " << ep.count() << '\n'
        << "valid:     " << (ep.valid ? "yes" : "no") << '\n'
        << "distance_km elevation_m\n";
    for (std::size_t i = 0; i < ep.count(); ++i)
        out << fixed(ep.sampleDistanceKm(i), 3) << ' ' << fixed(ep.elevation_m[i], 1) << '\n';
}

void printPathCsv(const el::ElevationPath &ep, QTextStream &out)
{
    out << "distance_km,elevation_m,lat_deg,lon_deg\n";
    for (std::size_t i = 0; i < ep.count(); ++i) {
        const geo::GeoPoint p = ep.samplePoint(i);
        out << fixed(ep.sampleDistanceKm(i), 3) << ',' << fixed(ep.elevation_m[i], 1) << ','
            << fixed(p.lat_deg, 6) << ',' << fixed(p.lon_deg, 6) << '\n';
    }
}

void printPathJson(const el::ElevationPath &ep, const Common &c, QTextStream &out)
{
    QJsonArray path;
    for (const double e : ep.elevation_m)
        path.append(std::round(e * 10.0) / 10.0);
    const QJsonObject o{
        {QStringLiteral("lat1"), ep.p1.lat_deg},
        {QStringLiteral("lon1"), ep.p1.lon_deg},
        {QStringLiteral("lat2"), ep.p2.lat_deg},
        {QStringLiteral("lon2"), ep.p2.lon_deg},
        {QStringLiteral("distance_km"), ep.distanceKm()},
        {QStringLiteral("bearing12_deg"), ep.bearing12Deg()},
        {QStringLiteral("bearing21_deg"), ep.bearing21Deg()},
        {QStringLiteral("model"), QString::fromLatin1(el::model::name(c.model))},
        {QStringLiteral("step_width_m"), ep.step_width_m},
        {QStringLiteral("count"), static_cast<qint64>(ep.count())},
        {QStringLiteral("valid"), ep.valid},
        {QStringLiteral("elevation_m"), path},
    };
    out << QJsonDocument(o).toJson(QJsonDocument::Indented);
}

int path(const Common &c, QTextStream &out, QTextStream &err)
{
    const QString usage = QStringLiteral(
        "usage: jetsked-cli elevation path --my LOC|LAT,LON --dx LOC|LAT,LON [--format text|csv|json] "
        "[--model M]\n");
    std::optional<geo::GeoPoint> my;
    std::optional<geo::GeoPoint> dx;
    QString format = QStringLiteral("text");
    for (qsizetype i = 0; i < c.rest.size(); ++i) {
        if (i + 1 >= c.rest.size()) {
            err << usage;
            return kExitUsage;
        }
        const QString &opt = c.rest[i];
        const QString &val = c.rest[++i];
        if (opt == u"--my" || opt == u"--dx") {
            const auto p = parsePoint(val);
            if (!p) {
                err << "jetsked-cli elevation: cannot read position '" << val << "'\n";
                return kExitUsage;
            }
            (opt == u"--my" ? my : dx) = p;
        } else if (opt == u"--format" && (val == u"text" || val == u"csv" || val == u"json")) {
            format = val;
        } else {
            err << usage;
            return kExitUsage;
        }
    }
    if (!my || !dx) {
        err << usage;
        return kExitUsage;
    }
    const auto sources = openSources(c, err);
    if (!sources)
        return kExitData;
    auto ep = el::createElevationPath(*my, *dx, el::model::defaultStepWidthM(c.model),
                                      el::elevationFn(*sources->source));
    if (!ep) {
        err << "jetsked-cli elevation: " << ep.error().message << '\n';
        return kExitUsage;
    }
    if (format == u"csv")
        printPathCsv(*ep, out);
    else if (format == u"json")
        printPathJson(*ep, c, out);
    else
        printPathText(*ep, c, out);
    if (!ep->valid) {
        out.flush();
        err << "jetsked-cli elevation: tiles along the path are not downloaded or are damaged; "
               "run 'elevation fetch' for the area between the stations\n";
        return kExitData;
    }
    return kExitOk;
}

} // namespace

int runElevation(const QStringList &args, QTextStream &out, QTextStream &err)
{
    if (args.isEmpty() || (args[0] != u"fetch" && args[0] != u"at" && args[0] != u"path")) {
        err << "usage: jetsked-cli elevation fetch --bbox S,W,N,E | at LAT LON | path --my POS --dx POS"
               "  [--model M] [--mirror URL]\n";
        return kExitUsage;
    }
    const auto c = common(args.mid(1), err);
    if (!c)
        return kExitUsage;
    if (args[0] == u"fetch")
        return fetch(*c, out, err);
    return args[0] == u"at" ? at(*c, out, err) : path(*c, out, err);
}

} // namespace jetsked::cli
