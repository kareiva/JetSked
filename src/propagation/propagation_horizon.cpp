// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/propagation/propagation_horizon.h"

#include "jetsked/core/propagation_math.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QIODevice>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

namespace jetsked::propagation {

namespace {

constexpr std::array<char, 4> kMagic{'J', 'S', 'K', 'H'};
constexpr qint32 kBlobVersion = 1;

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::propagation", text);
}

int wholeDegree(double bearing_deg) noexcept
{
    if (!std::isfinite(bearing_deg))
        return 0;
    double b = std::fmod(bearing_deg, 360.0);
    if (b < 0.0)
        b += 360.0;
    return std::clamp(static_cast<int>(b), 0, PropagationHorizon::kBearings - 1);
}

} // namespace

PropagationHorizon::PropagationHorizon(const HorizonKey &key,
                                       const std::array<HorizonPoint, kBearings> &points, bool valid)
    : m_key(key), m_points(points), m_valid(valid)
{}

const HorizonPoint &PropagationHorizon::at(double bearing_deg) const noexcept
{
    return m_points[static_cast<std::size_t>(wholeDegree(bearing_deg))];
}

bool PropagationHorizon::isLocallyObstructed(const elevation::LocalObstruction &obstruction,
                                             double antenna_height_m) const noexcept
{
    for (int i = 0; i < kBearings; ++i) {
        const auto o = obstruction.epsilonRad(antenna_height_m, i);
        if (o && m_points[static_cast<std::size_t>(i)].eps_min_rad < *o)
            return true;
    }
    return false;
}

double PropagationHorizon::effectiveEpsRad(double bearing_deg, const elevation::LocalObstruction *obstruction,
                                           double antenna_height_m) const noexcept
{
    const double terrain = at(bearing_deg).eps_min_rad;
    if (!obstruction)
        return terrain;
    const auto o = obstruction->epsilonRad(antenna_height_m, bearing_deg);
    return o ? std::max(terrain, *o) : terrain;
}

QByteArray PropagationHorizon::toBlob() const
{
    QByteArray out;
    QDataStream s(&out, QIODevice::WriteOnly);
    s.setByteOrder(QDataStream::LittleEndian);
    s.setFloatingPointPrecision(QDataStream::DoublePrecision);
    s.writeRawData(kMagic.data(), static_cast<int>(kMagic.size()));
    s << kBlobVersion;
    for (const HorizonPoint &p : m_points)
        s << p.dist_km << p.eps_min_rad << p.elv_m;
    return out;
}

Result<PropagationHorizon> PropagationHorizon::fromBlob(const HorizonKey &key, const QByteArray &blob)
{
    QDataStream s(blob);
    s.setByteOrder(QDataStream::LittleEndian);
    s.setFloatingPointPrecision(QDataStream::DoublePrecision);
    std::array<char, 4> magic{};
    qint32 version = 0;
    if (s.readRawData(magic.data(), 4) != 4 || magic != kMagic)
        return fail(tr("not a JetSked horizon"));
    s >> version;
    if (version != kBlobVersion)
        return fail(tr("unsupported horizon version %1").arg(version));
    std::array<HorizonPoint, kBearings> points{};
    for (HorizonPoint &p : points)
        s >> p.dist_km >> p.eps_min_rad >> p.elv_m;
    if (s.status() != QDataStream::Ok || !s.atEnd())
        return fail(tr("damaged horizon"));
    return PropagationHorizon(key, points, true);
}

// port of ScoutBase.Propagation/PropagationDatabase.cs:PropagationHorizonCreate
Result<PropagationHorizon> createPropagationHorizon(const HorizonRequest &request,
                                                    const elevation::ElevationFn &elevation,
                                                    const std::stop_token &stop,
                                                    const HorizonProgress &progress, Quirks quirks)
{
    const HorizonKey &k = request.key;
    if (!(k.step_m > 0.0) || !(k.dist_km > 0.0) || !geo::isValid(k.position))
        return fail(tr("invalid horizon request"));

    std::array<HorizonPoint, PropagationHorizon::kBearings> hor{};
    bool valid = true;
    const double nf = request.near_field_m / 1000.0;
    for (int j = 0; j < PropagationHorizon::kBearings; ++j) {
        if (stop.stop_requested())
            return fail(tr("cancelled"));
        auto ep =
            elevation::createElevationPathFromBearing(k.position, j, k.dist_km, k.step_m, elevation, stop);
        if (!ep) {
            if (stop.stop_requested())
                return fail(tr("cancelled"));
            valid = false; // upstream swallows the exception and leaves the bearing empty
            continue;
        }
        HorizonPoint hp{.dist_km = 0.0, .eps_min_rad = std::numeric_limits<double>::lowest(), .elv_m = 0.0};
        for (std::size_t i = 0; i < ep->count(); ++i) {
            const double d = static_cast<double>(i) * k.step_m / 1000.0;
            const double de = d > nf ? d : nf; // near-field suppression
            const double f1c =
                f1RadiusM(k.qrg_ghz, de, quirks == Quirks::Upstream ? k.dist_km : k.dist_km - de) *
                k.f1_clearance;
            const double eps = epsilonFromHeights(k.h_m, de, ep->elevation_m[i] + f1c, k.radius_km);
            if (eps > hp.eps_min_rad) {
                hp.eps_min_rad = eps;
                hp.dist_km = d;
                hp.elv_m = ep->elevation_m[i];
            }
        }
        hor[static_cast<std::size_t>(j)] = hp;
        valid = valid && ep->valid;
        if (progress)
            progress(j, hp);
    }
    return PropagationHorizon(k, hor, valid);
}

Result<PropagationHorizon> findOrCreatePropagationHorizon(PropagationCache *cache,
                                                          const HorizonRequest &request,
                                                          const elevation::ElevationFn &elevation,
                                                          const std::stop_token &stop,
                                                          const HorizonProgress &progress)
{
    if (cache) {
        auto hit = cache->findHorizon(request.key);
        if (!hit)
            return std::unexpected(hit.error());
        if (*hit) {
            if (auto h = PropagationHorizon::fromBlob(request.key, **hit))
                return h;
            // a damaged row is recomputed and overwritten below
        }
    }
    auto horizon = createPropagationHorizon(request, elevation, stop, progress);
    if (horizon && cache && horizon->isValid()) {
        const auto now = std::chrono::time_point_cast<std::chrono::seconds>(std::chrono::system_clock::now());
        if (auto stored = cache->storeHorizon(request.key, horizon->toBlob(), now); !stored)
            return std::unexpected(stored.error());
    }
    return horizon;
}

} // namespace jetsked::propagation
