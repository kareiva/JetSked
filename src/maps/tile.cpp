// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/maps/tile.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace jetsked::maps {

bool TileId::isValid() const noexcept
{
    return zoom >= 0 && zoom <= kMaxZoom && x >= 0 && y >= 0 && x < tilesPerAxis(zoom) &&
           y < tilesPerAxis(zoom);
}

QPointF toWorldPx(const geo::GeoPoint &p, int zoom) noexcept
{
    const double size = worldSizePx(zoom);
    const double lat = std::clamp(p.lat_deg, -kMaxLatDeg, kMaxLatDeg) * std::numbers::pi / 180.0;
    const double x = (p.lon_deg + 180.0) / 360.0 * size;
    const double y = (1.0 - std::asinh(std::tan(lat)) / std::numbers::pi) / 2.0 * size;
    return {x, y};
}

geo::GeoPoint fromWorldPx(const QPointF &px, int zoom) noexcept
{
    const double size = worldSizePx(zoom);
    double lon = px.x() / size * 360.0 - 180.0;
    lon = std::fmod(lon + 180.0, 360.0);
    if (lon < 0.0)
        lon += 360.0;
    lon -= 180.0;
    const double n = std::numbers::pi * (1.0 - 2.0 * px.y() / size);
    const double lat = std::atan(std::sinh(n)) * 180.0 / std::numbers::pi;
    return {.lat_deg = std::clamp(lat, -kMaxLatDeg, kMaxLatDeg), .lon_deg = lon};
}

QList<TileId> tilesFor(const QRectF &world_rect, int zoom, int margin_tiles)
{
    QList<TileId> out;
    if (zoom < 0 || zoom > kMaxZoom || !world_rect.isValid())
        return out;
    const int n = tilesPerAxis(zoom);
    const int x0 = static_cast<int>(std::floor(world_rect.left() / kTileSize)) - margin_tiles;
    const int x1 = static_cast<int>(std::floor(world_rect.right() / kTileSize)) + margin_tiles;
    const int y0 = std::max(0, static_cast<int>(std::floor(world_rect.top() / kTileSize)) - margin_tiles);
    const int y1 =
        std::min(n - 1, static_cast<int>(std::floor(world_rect.bottom() / kTileSize)) + margin_tiles);
    const double cx = world_rect.center().x() / kTileSize - 0.5;
    const double cy = world_rect.center().y() / kTileSize - 0.5;
    struct Item {
        TileId id;
        double d2;
    };
    std::vector<Item> items;
    const int span = std::min(x1 - x0 + 1, n); // never more than the world
    for (int y = y0; y <= y1; ++y)
        for (int i = 0; i < span; ++i) {
            const int x = x0 + i;
            const int wx = ((x % n) + n) % n;
            items.push_back(
                {.id = {.zoom = zoom, .x = wx, .y = y}, .d2 = (x - cx) * (x - cx) + (y - cy) * (y - cy)});
        }
    std::ranges::stable_sort(items, {}, &Item::d2);
    out.reserve(static_cast<qsizetype>(items.size()));
    for (const auto &i : items)
        out.push_back(i.id);
    return out;
}

} // namespace jetsked::maps
