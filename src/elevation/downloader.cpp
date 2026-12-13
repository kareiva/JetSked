// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/elevation/downloader.h"

#include "jetsked/elevation/logging.h"
#include "jetsked/version.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QEventLoop>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <set>
#include <utility>

namespace jetsked::elevation {

namespace {

constexpr qint64 kMaxJsonBytes = qint64{64} * 1024 * 1024; // the glo30 manifest is ~5 MB

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::elevation", text);
}

QString qpath(const std::filesystem::path &p)
{
    return QString::fromStdString(p.string());
}

/// GET \p url into memory, refusing bodies larger than \p max_bytes.
Result<QByteArray> get(QNetworkAccessManager &nam, const QUrl &url, qint64 max_bytes, int timeout_ms,
                       const std::stop_token &stop)
{
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, elevationUserAgent());
    // A redirect may stay on the mirror's host, never leave it.
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    req.setTransferTimeout(timeout_ms);

    QNetworkReply *reply = nam.get(req);
    QByteArray body;
    bool too_big = false;
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&] {
        body += reply->readAll();
        if (body.size() > max_bytes) {
            too_big = true;
            reply->abort();
        }
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (stop.stop_requested())
            reply->abort();
    });
    poll.start(100);
    if (!reply->isFinished())
        loop.exec();
    body += reply->readAll();
    reply->deleteLater();

    if (stop.stop_requested())
        return fail(tr("cancelled"));
    if (too_big || body.size() > max_bytes)
        return fail(tr("%1: response is larger than expected").arg(url.toDisplayString()));
    if (reply->error() != QNetworkReply::NoError)
        return fail(QStringLiteral("%1: %2").arg(url.toDisplayString(), reply->errorString()));
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status != 0 && status != 200)
        return fail(tr("%1: HTTP status %2").arg(url.toDisplayString()).arg(status));
    return body;
}

Result<void> writeAtomically(const std::filesystem::path &path, const QByteArray &data)
{
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    QSaveFile f(qpath(path));
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit())
        return fail(tr("cannot write %1: %2").arg(qpath(path), f.errorString()));
    return {};
}

std::optional<QByteArray> fileSha256Hex(const std::filesystem::path &path)
{
    QFile f(qpath(path));
    if (!f.open(QIODevice::ReadOnly))
        return std::nullopt;
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(&f))
        return std::nullopt;
    return h.result().toHex();
}

} // namespace

std::vector<TileKey> tilesInBox(const geo::GeoRect &box)
{
    std::vector<TileKey> out;
    const auto lo = [](double v) { return static_cast<int>(std::floor(v)); };
    // The last tile is the one containing the edge, unless the edge is a whole degree.
    const auto hi = [](double v, int first) { return std::max(first, static_cast<int>(std::ceil(v)) - 1); };
    const int s0 = std::clamp(lo(box.min_lat_deg), -90, 89);
    const int s1 = std::clamp(hi(box.max_lat_deg, s0), -90, 89);

    std::vector<int> wests;
    const int w0 = std::clamp(lo(box.min_lon_deg), -180, 179);
    if (box.min_lon_deg <= box.max_lon_deg) {
        for (int w = w0, w1 = std::clamp(hi(box.max_lon_deg, w0), -180, 179); w <= w1; ++w)
            wests.push_back(w);
    } else { // crosses the antimeridian
        for (int w = w0; w <= 179; ++w)
            wests.push_back(w);
        for (int w = -180, w1 = std::clamp(hi(box.max_lon_deg, -180), -180, 179); w <= w1; ++w)
            wests.push_back(w);
    }
    for (int s = s0; s <= s1; ++s)
        for (const int w : wests)
            out.push_back({.south = s, .west = w});
    return out;
}

QByteArray elevationUserAgent()
{
    return QByteArrayLiteral("JetSked/") +
           QByteArray(kVersion.data(), static_cast<qsizetype>(kVersion.size()));
}

Downloader::Downloader(QUrl mirror, std::filesystem::path elevation_root)
    : m_mirror(std::move(mirror)), m_root(std::move(elevation_root))
{
    if (!m_mirror.path().endsWith(u'/'))
        m_mirror.setPath(m_mirror.path() + u'/');
}

Result<Manifest> Downloader::localManifest(Model model) const
{
    QFile f(qpath(m_root / model::name(model) / "manifest.json"));
    if (!f.open(QIODevice::ReadOnly))
        return fail(tr("no local manifest for %1").arg(QString::fromLatin1(model::name(model))));
    return parseManifest(f.read(kMaxJsonBytes));
}

std::vector<TileKey> nearestFirst(std::vector<TileKey> keys, const geo::GeoPoint &centre)
{
    const auto dist = [&centre](const TileKey &k) {
        return geo::distanceKm(centre, {.lat_deg = k.south + 0.5, .lon_deg = k.west + 0.5});
    };
    std::ranges::stable_sort(keys, [&dist](const TileKey &a, const TileKey &b) { return dist(a) < dist(b); });
    return keys;
}

geo::GeoRect boxAround(const geo::GeoPoint &centre, double radius_km)
{
    constexpr double kKmPerDegree = 111.195; // mean earth radius 6371 km
    const double dlat = radius_km / kKmPerDegree;
    const double south = std::max(-90.0, centre.lat_deg - dlat);
    const double north = std::min(90.0, centre.lat_deg + dlat);
    // the widest point of the circle is at the box's edge nearest a pole
    const double widest = std::max(std::abs(south), std::abs(north));
    const double cos_lat = std::cos(widest * std::numbers::pi / 180.0);
    if (north >= 89.9 || south <= -89.9 || cos_lat <= 0.0 || dlat / cos_lat >= 180.0)
        return {.min_lat_deg = south, .min_lon_deg = -180.0, .max_lat_deg = north, .max_lon_deg = 180.0};
    const double dlon = dlat / cos_lat;
    const auto wrap = [](double lon) { return lon > 180.0 ? lon - 360.0 : lon < -180.0 ? lon + 360.0 : lon; };
    return {.min_lat_deg = south,
            .min_lon_deg = wrap(centre.lon_deg - dlon),
            .max_lat_deg = north,
            .max_lon_deg = wrap(centre.lon_deg + dlon)};
}

Result<FetchReport> Downloader::fetch(Model model, const geo::GeoRect &box, const std::stop_token &stop,
                                      const Progress &progress,
                                      const std::optional<geo::GeoPoint> &nearest_first) const
{
    QNetworkAccessManager nam;
    const QString name = QString::fromLatin1(model::name(model));

    auto index_json =
        get(nam, m_mirror.resolved(QUrl(QStringLiteral("index.json"))), kMaxJsonBytes, m_timeout_ms, stop);
    if (!index_json)
        return std::unexpected(index_json.error());
    auto index = parseIndex(*index_json);
    if (!index)
        return fail(tr("index.json: %1").arg(index.error().message));
    if (std::ranges::none_of(index->models, [&](const IndexModel &m) { return m.model == model; }))
        return fail(tr("the mirror does not offer the %1 model").arg(name));

    auto manifest_json = get(nam, m_mirror.resolved(QUrl(name + QStringLiteral("/manifest.json"))),
                             kMaxJsonBytes, m_timeout_ms, stop);
    if (!manifest_json)
        return std::unexpected(manifest_json.error());
    auto manifest = parseManifest(*manifest_json);
    if (!manifest)
        return fail(tr("%1/manifest.json: %2").arg(name, manifest.error().message));
    if (manifest->model != model)
        return fail(tr("%1/manifest.json describes another model").arg(name));

    const std::filesystem::path dir = m_root / model::name(model);
    if (auto saved = writeAtomically(dir / "manifest.json", *manifest_json); !saved)
        return std::unexpected(saved.error());

    FetchReport report;
    const std::vector<TileKey> keys =
        nearest_first ? nearestFirst(tilesInBox(box), *nearest_first) : tilesInBox(box);
    report.requested = keys.size();
    std::size_t done = 0;
    for (const TileKey key : keys) {
        if (stop.stop_requested())
            return fail(tr("cancelled"));
        if (progress)
            progress(done, keys.size());
        ++done;

        const std::filesystem::path path = dir / tileRelPath(key);
        const auto it = manifest->tiles.find(key);
        std::error_code ec;
        if (it == manifest->tiles.end()) { // open water now
            if (std::filesystem::remove(path, ec))
                ++report.removed;
            continue;
        }
        ++report.published;
        const ManifestTile &entry = it->second;
        if (const auto sha = fileSha256Hex(path); sha && sha->toStdString() == entry.sha256) {
            ++report.up_to_date;
            continue;
        }

        const QString tile = QString::fromStdString(tileName(key));
        auto blob = get(nam, m_mirror.resolved(QUrl(name + u'/' + QString::fromStdString(entry.path))),
                        static_cast<qint64>(entry.bytes), m_timeout_ms, stop);
        if (!blob) {
            if (stop.stop_requested())
                return fail(tr("cancelled"));
            report.failures.push_back(tile + QStringLiteral(": ") + blob.error().message);
            continue;
        }
        const QByteArray sha = QCryptographicHash::hash(*blob, QCryptographicHash::Sha256).toHex();
        if (std::cmp_not_equal(blob->size(), entry.bytes) || sha.toStdString() != entry.sha256) {
            report.failures.push_back(tile + QStringLiteral(": ") +
                                      tr("size or sha256 does not match the manifest"));
            continue;
        }
        const auto decoded =
            decodeTile(std::as_bytes(std::span(blob->constData(), static_cast<std::size_t>(blob->size()))));
        if (!decoded || decoded->key() != key || decoded->header().model != model) {
            report.failures.push_back(
                tile + QStringLiteral(": ") +
                (decoded ? tr("tile does not match its name") : decoded.error().message));
            continue;
        }
        if (auto w = writeAtomically(path, *blob); !w) {
            report.failures.push_back(tile + QStringLiteral(": ") + w.error().message);
            continue;
        }
        ++report.downloaded;
        report.bytes += entry.bytes;
    }
    if (progress)
        progress(done, keys.size());
    qCDebug(jetsked_elevation).noquote()
        << QStringLiteral("%1: %2 tiles downloaded, %3 up to date, %4 failed")
               .arg(name)
               .arg(report.downloaded)
               .arg(report.up_to_date)
               .arg(report.failures.size());
    return report;
}

} // namespace jetsked::elevation
