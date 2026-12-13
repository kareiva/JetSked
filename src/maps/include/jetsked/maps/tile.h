// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// Web Mercator ("slippy map") tile maths: 256-pixel tiles, zoom 0 = one tile
// for the world. Used by the tile cache, the fetcher and the map widget.

#include "jetsked/core/geo.h"

#include <QList>
#include <QPointF>
#include <QRectF>

#include <cstdint>

namespace jetsked::maps {

inline constexpr int kTileSize = 256;
inline constexpr int kMaxZoom = 19;
/// Web Mercator's latitude limit [deg].
inline constexpr double kMaxLatDeg = 85.05112877980659;

struct TileId {
    int zoom = 0;
    int x = 0;
    int y = 0;

    /// Packed into one integer (for signals and hash keys).
    [[nodiscard]] std::uint64_t key() const noexcept
    {
        return (static_cast<std::uint64_t>(zoom) << 58U) | (static_cast<std::uint64_t>(x) << 29U) |
               static_cast<std::uint64_t>(y);
    }
    [[nodiscard]] static TileId fromKey(std::uint64_t k) noexcept
    {
        constexpr std::uint64_t mask = (1ULL << 29U) - 1U;
        return {.zoom = static_cast<int>(k >> 58U),
                .x = static_cast<int>((k >> 29U) & mask),
                .y = static_cast<int>(k & mask)};
    }
    /// x and y inside the zoom level's grid.
    [[nodiscard]] bool isValid() const noexcept;
    /// The tile one zoom level up that contains this one.
    [[nodiscard]] TileId parent() const noexcept { return {.zoom = zoom - 1, .x = x / 2, .y = y / 2}; }

    bool operator==(const TileId &) const = default;
};

/// Number of tiles along one axis at \p zoom.
[[nodiscard]] constexpr int tilesPerAxis(int zoom) noexcept
{
    return static_cast<int>(1U << static_cast<unsigned>(zoom));
}
/// Size of the world in pixels at \p zoom.
[[nodiscard]] constexpr double worldSizePx(int zoom) noexcept
{
    return static_cast<double>(kTileSize) * tilesPerAxis(zoom);
}

/// Position → world pixel at \p zoom (latitude clamped to ±kMaxLatDeg).
[[nodiscard]] QPointF toWorldPx(const geo::GeoPoint &p, int zoom) noexcept;
/// World pixel → position; x wraps around the antimeridian.
[[nodiscard]] geo::GeoPoint fromWorldPx(const QPointF &px, int zoom) noexcept;

/// The tiles covering \p world_rect (world pixels at \p zoom), grown by
/// \p margin_tiles on each side, x wrapped, y clipped. Ordered from the
/// centre outwards, so the visible middle is fetched first.
[[nodiscard]] QList<TileId> tilesFor(const QRectF &world_rect, int zoom, int margin_tiles = 1);

} // namespace jetsked::maps
