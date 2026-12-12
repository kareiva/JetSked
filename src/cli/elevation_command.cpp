// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// `jetsked-cli elevation fetch|at`.

#include "jetsked/core/paths.h"
#include "jetsked/core/settings.h"
#include "jetsked/elevation/downloader.h"
#include "jetsked/elevation/tile_store.h"

#include <QUrl>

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

    // glo30 falls back to glo90 (docs/elevation-format.md).
    std::vector<el::Model> chain{c.model};
    if (c.model == el::Model::Glo30)
        chain.push_back(el::Model::Glo90);
    const el::Downloader dl(QUrl(c.settings.elevation_mirror_url), c.root);
    std::vector<std::unique_ptr<el::TileStore>> stores;
    std::vector<const el::TileStore *> ptrs;
    for (const el::Model m : chain) {
        auto manifest = dl.localManifest(m);
        if (!manifest) {
            if (m != c.model)
                continue; // the fallback model is optional
            err << "jetsked-cli elevation: no " << QString::fromLatin1(el::model::name(m))
                << " data yet; run 'jetsked-cli elevation fetch --bbox ...' first\n";
            return kExitData;
        }
        std::set<el::TileKey> keys;
        for (const auto &[k, t] : manifest->tiles)
            keys.insert(k);
        auto store = std::make_unique<el::TileStore>(c.root / el::model::name(m), m);
        store->setPublishedTiles(std::move(keys));
        ptrs.push_back(store.get());
        stores.push_back(std::move(store));
    }
    const el::ElevationSource source(ptrs);
    const auto s = source.elevationAt(geo::GeoPoint{.lat_deg = *lat, .lon_deg = *lon});
    out << "elevation: " << QString::number(s.elevation_m, 'f', 1) << " m\n"
        << "model:     " << QString::fromLatin1(el::model::name(c.model)) << '\n';
    if (!s.complete) {
        err << "jetsked-cli elevation: a tile here is not downloaded or is damaged; run 'elevation fetch'\n";
        return kExitData;
    }
    return kExitOk;
}

} // namespace

int runElevation(const QStringList &args, QTextStream &out, QTextStream &err)
{
    if (args.isEmpty() || (args[0] != u"fetch" && args[0] != u"at")) {
        err << "usage: jetsked-cli elevation fetch --bbox S,W,N,E | at LAT LON  [--model M] [--mirror URL]\n";
        return kExitUsage;
    }
    const auto c = common(args.mid(1), err);
    if (!c)
        return kExitUsage;
    return args[0] == u"fetch" ? fetch(*c, out, err) : at(*c, out, err);
}

} // namespace jetsked::cli
