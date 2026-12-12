// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/elevation/tile_store.h"

#include "jetsked/elevation/logging.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace jetsked::elevation {

TileStore::TileStore(std::filesystem::path dir, Model model, std::size_t cache_bytes)
    : m_dir(std::move(dir)), m_model(model), m_cache_bytes(cache_bytes)
{}

void TileStore::setPublishedTiles(std::optional<std::set<TileKey>> tiles)
{
    const std::scoped_lock lock(m_mutex);
    m_published = std::move(tiles);
}

void TileStore::clearCache()
{
    const std::scoped_lock lock(m_mutex);
    m_lru.clear();
    m_index.clear();
    m_cached_bytes = 0;
}

TileStore::Lookup TileStore::tile(TileKey key) const
{
    {
        const std::scoped_lock lock(m_mutex);
        if (m_published && !m_published->contains(key))
            return {.state = State::Water, .tile = nullptr};
        if (const auto it = m_index.find(key); it != m_index.end()) {
            m_lru.splice(m_lru.begin(), m_lru, it->second);
            return {.state = State::Present, .tile = it->second->second};
        }
    }

    // Decode outside the lock; two threads may decode the same tile once.
    const std::filesystem::path path = m_dir / tileRelPath(key);
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        const std::scoped_lock lock(m_mutex);
        return {.state = m_published ? State::NotDownloaded : State::Water, .tile = nullptr};
    }
    auto decoded = readTile(path);
    if (!decoded || decoded->key() != key || decoded->header().model != m_model) {
        qCWarning(jetsked_elevation).noquote()
            << (decoded ? QStringLiteral("%1: tile does not match its file name")
                              .arg(QString::fromStdString(path.string()))
                        : decoded.error().message);
        return {.state = State::Corrupt, .tile = nullptr};
    }
    const auto shared = std::make_shared<const Tile>(std::move(*decoded));

    const std::scoped_lock lock(m_mutex);
    if (const auto it = m_index.find(key); it != m_index.end())
        return {.state = State::Present, .tile = it->second->second};
    m_lru.emplace_front(key, shared);
    m_index.emplace(key, m_lru.begin());
    m_cached_bytes += shared->memoryBytes();
    while (m_cached_bytes > m_cache_bytes && m_lru.size() > 1) {
        m_cached_bytes -= m_lru.back().second->memoryBytes();
        m_index.erase(m_lru.back().first);
        m_lru.pop_back();
    }
    return {.state = State::Present, .tile = shared};
}

std::optional<std::int16_t> TileStore::sampleAt(const Tile &t, long row, long col, bool &incomplete) const
{
    const auto rows = static_cast<long>(t.rows());
    const auto cols = static_cast<long>(t.cols());
    if (row >= 0 && row < rows && col >= 0 && col < cols) {
        const std::int16_t v = t.at(static_cast<std::uint32_t>(row), static_cast<std::uint32_t>(col));
        return v == kNoData ? std::nullopt : std::optional(v);
    }

    // Outside this tile: take the nearest sample of the neighbour in that direction.
    TileKey nk = t.key();
    if (row < 0)
        ++nk.south;
    else if (row >= rows)
        --nk.south;
    if (col < 0)
        nk.west = nk.west == -180 ? 179 : nk.west - 1;
    else if (col >= cols)
        nk.west = nk.west == 179 ? -180 : nk.west + 1;

    const auto clampedHere = [&] -> std::optional<std::int16_t> {
        const std::int16_t v = t.at(static_cast<std::uint32_t>(std::clamp(row, 0L, rows - 1)),
                                    static_cast<std::uint32_t>(std::clamp(col, 0L, cols - 1)));
        return v == kNoData ? std::nullopt : std::optional(v);
    };
    if (nk.south < -90 || nk.south > 89)
        return clampedHere();

    const Lookup n = tile(nk);
    if (!n.tile) {
        incomplete = incomplete || n.state == State::NotDownloaded || n.state == State::Corrupt;
        return clampedHere();
    }
    const double lat = t.latOf(static_cast<double>(row));
    double lon = t.lonOf(static_cast<double>(col));
    if (lon >= 180.0)
        lon -= 360.0;
    else if (lon < -180.0)
        lon += 360.0;
    const auto nr = std::clamp(std::lround(n.tile->rowOf(lat)), 0L, static_cast<long>(n.tile->rows()) - 1);
    const auto nc = std::clamp(std::lround(n.tile->colOf(lon)), 0L, static_cast<long>(n.tile->cols()) - 1);
    const std::int16_t v = n.tile->at(static_cast<std::uint32_t>(nr), static_cast<std::uint32_t>(nc));
    return v == kNoData ? std::nullopt : std::optional(v);
}

TileStore::Sample TileStore::elevationAt(const geo::GeoPoint &p) const
{
    Sample s;
    const Lookup l = tile(tileKeyFor(p));
    if (!l.tile) {
        s.incomplete = l.state == State::NotDownloaded || l.state == State::Corrupt;
        return s;
    }
    const Tile &t = *l.tile;
    const double r = t.rowOf(p.lat_deg);
    const double c = t.colOf(p.lon_deg);
    const double r0 = std::floor(r);
    const double c0 = std::floor(c);
    const double fr = r - r0;
    const double fc = c - c0;
    const auto ir = static_cast<long>(r0);
    const auto ic = static_cast<long>(c0);

    const auto v00 = sampleAt(t, ir, ic, s.incomplete);
    const auto v01 = sampleAt(t, ir, ic + 1, s.incomplete);
    const auto v10 = sampleAt(t, ir + 1, ic, s.incomplete);
    const auto v11 = sampleAt(t, ir + 1, ic + 1, s.incomplete);
    if (!v00 || !v01 || !v10 || !v11)
        return s;
    const double top = (*v00 * (1.0 - fc)) + (*v01 * fc);
    const double bottom = (*v10 * (1.0 - fc)) + (*v11 * fc);
    s.elevation_m = (top * (1.0 - fr)) + (bottom * fr);
    return s;
}

ElevationSource::ElevationSource(std::vector<const TileStore *> stores) : m_stores(std::move(stores)) {}

Model ElevationSource::model() const noexcept
{
    return m_stores.empty() ? Model::Globe : m_stores.front()->model();
}

ElevationSource::Sample ElevationSource::elevationAt(const geo::GeoPoint &p) const
{
    Sample out;
    for (const TileStore *store : m_stores) {
        const TileStore::Sample s = store->elevationAt(p);
        out.complete = out.complete && !s.incomplete;
        if (s.elevation_m) {
            out.elevation_m = *s.elevation_m;
            return out;
        }
    }
    return out; // open water
}

} // namespace jetsked::elevation
