// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/net/nearest_service.h"

#include "jetsked/core/callsign.h"
#include "jetsked/core/maidenhead.h"
#include "jetsked/elevation/elevation_path.h"
#include "jetsked/net/logging.h"
#include "jetsked/propagation/path_builder.h"

#include <QString>

#include <algorithm>
#include <climits>
#include <utility>

namespace jetsked::net {

namespace st = jetsked::stations;
namespace pr = jetsked::propagation;

struct NearestService::Impl {
    Config config;
    elevation::ElevationFn elevation;
    bool opened = false;
    std::optional<st::StationDatabase> stations;
    std::optional<pr::PropagationCache> cache;

    void open()
    {
        if (opened)
            return;
        opened = true;
        if (config.data_dir.isEmpty())
            return;
        if (auto db = st::StationDatabase::open(st::StationDatabase::defaultFile(config.data_dir)))
            stations = std::move(*db);
        else
            qCWarning(jetsked_net).noquote() << "station database unavailable:" << db.error().message;
        if (auto c = pr::PropagationCache::open(pr::cacheFile(config.data_dir, config.model)))
            cache = std::move(*c);
        else
            qCWarning(jetsked_net).noquote() << "propagation cache unavailable:" << c.error().message;
    }

    Result<ResolvedStation> resolve(const StationQuery &q, Band band)
    {
        // port of MapDlg.cs:LocationFindOrCreate; a database error falls back
        // to the locator alone rather than failing the request
        std::optional<st::Location> location;
        if (stations) {
            if (auto l = stations->findOrCreate(q.call, q.loc))
                location = std::move(*l);
            else
                qCWarning(jetsked_net).noquote() << "station lookup failed:" << l.error().message;
        }
        if (!location) {
            auto l = st::locationFromLoc(
                q.call, q.loc,
                std::chrono::time_point_cast<std::chrono::seconds>(std::chrono::system_clock::now()));
            if (!l)
                return fail(QStringLiteral("invalid station %1 %2")
                                .arg(QString::fromStdString(q.call), QString::fromStdString(q.loc)));
            location = std::move(*l);
        }
        ResolvedStation r;
        r.site = st::resolveSite(*location, elevation, config.settings.best_case_elevation,
                                 elevation::model::defaultStepWidthM(config.model));
        const std::string loc6 = location->loc.substr(0, 6);
        if (stations) {
            if (auto qrv = stations->qrvOrDefault(location->call, loc6, band))
                r.qrv = *qrv;
            else
                r.qrv = st::defaultQrv(location->call, loc6, band);
        } else {
            r.qrv = st::defaultQrv(location->call, loc6, band);
        }
        return r;
    }
};

namespace {

/// Upper-cased, trimmed copy.
std::string upper(std::string_view s)
{
    while (!s.empty() && s.front() == ' ')
        s.remove_prefix(1);
    while (!s.empty() && s.back() == ' ')
        s.remove_suffix(1);
    std::string out(s);
    std::ranges::transform(out, out.begin(), [](unsigned char c) {
        return static_cast<char>((c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c);
    });
    return out;
}

Result<void> check(const PathQuery &q)
{
    if (q.band == Band::None || q.band == Band::All)
        return fail(QStringLiteral("no band"));
    for (const StationQuery *s : {&q.my, &q.dx}) {
        if (!callsign::isValid(s->call))
            return fail(QStringLiteral("invalid callsign '%1'").arg(QString::fromStdString(s->call)));
        if (!maidenhead::isValid(s->loc))
            return fail(QStringLiteral("invalid locator '%1'").arg(QString::fromStdString(s->loc)));
    }
    return {};
}

} // namespace

NearestService::NearestService(Config config) : m_impl(std::make_unique<Impl>())
{
    m_impl->config = std::move(config);
    if (m_impl->config.source)
        m_impl->elevation = elevation::elevationFn(*m_impl->config.source);
    else
        m_impl->elevation = [](const geo::GeoPoint &) { return elevation::ElevationSource::Sample{}; };
}

NearestService::~NearestService() = default;
NearestService::NearestService(NearestService &&) noexcept = default;
NearestService &NearestService::operator=(NearestService &&) noexcept = default;

const NearestService::Config &NearestService::config() const noexcept
{
    return m_impl->config;
}

Result<PathResult> NearestService::path(const PathQuery &query, const std::stop_token &stop)
{
    PathQuery q = query;
    for (StationQuery *s : {&q.my, &q.dx}) {
        s->call = upper(s->call);
        s->loc = upper(s->loc);
    }
    if (auto ok = check(q); !ok)
        return std::unexpected(ok.error());
    m_impl->open();
    auto my = m_impl->resolve(q.my, q.band);
    if (!my)
        return std::unexpected(my.error());
    auto dx = m_impl->resolve(q.dx, q.band);
    if (!dx)
        return std::unexpected(dx.error());

    // D33: everything from the requested band, not the GUI's
    const BandSetting bs = defaultBandSetting(q.band);
    const pr::PathRequest request{
        .ends = {.p1 = my->site.location.position,
                 .h1_m = my->antennaAslM(),
                 .p2 = dx->site.location.position,
                 .h2_m = dx->antennaAslM()},
        .settings = {.qrg_ghz = bands::toGHz(q.band),
                     .radius_km = bs.effectiveRadiusKm(),
                     .f1_clearance = bs.f1_clearance,
                     .step_m = elevation::model::defaultStepWidthM(m_impl->config.model)},
        .near_field_m = pr::kDefaultNearFieldM,
        .local_obstruction_rad = std::nullopt,
    };
    auto path = pr::findOrCreatePropagationPath(m_impl->cache ? &*m_impl->cache : nullptr, request,
                                                m_impl->elevation, stop);
    if (!path)
        return std::unexpected(path.error());
    const bool complete = path->isValid() && my->site.complete && dx->site.complete;
    return PathResult{
        .my = std::move(*my), .dx = std::move(*dx), .band_setting = bs, .path = *path, .complete = complete};
}

Result<NearestResult> NearestService::nearest(const PathQuery &q, std::chrono::system_clock::time_point at,
                                              const std::stop_token &stop)
{
    auto p = path(q, stop);
    if (!p)
        return std::unexpected(p.error());
    NearestResult r{.path = std::move(*p), .at = at, .planes = {}};
    if (!m_impl->config.planes)
        return r;
    aircraft::NearestParams params = m_impl->config.params;
    params.max_dist_km = r.path.band_setting.max_distance_km;
    const auto planes = m_impl->config.planes->getAll(at);
    r.planes = aircraft::nearestPlanes(at, r.path.path, planes, params);
    std::ranges::sort(r.planes, [](const aircraft::NearestPlane &a, const aircraft::NearestPlane &b) {
        if (a.potential != b.potential)
            return a.potential > b.potential;
        return a.minutes.value_or(INT_MAX) < b.minutes.value_or(INT_MAX);
    });
    return r;
}

} // namespace jetsked::net
