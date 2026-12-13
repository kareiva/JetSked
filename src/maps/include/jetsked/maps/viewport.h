// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// What part of the Web Mercator world a map shows: centre, zoom and size in
// pixels. Shared by the map widget and its overlay layers; no widgets here.

#include "jetsked/core/geo.h"
#include "jetsked/maps/tile.h"

#include <QList>
#include <QPointF>
#include <QRectF>
#include <QSizeF>

namespace jetsked::maps {

class Viewport {
public:
    Viewport() = default;
    Viewport(const geo::GeoPoint &center, int zoom, const QSizeF &size_px);

    [[nodiscard]] geo::GeoPoint center() const noexcept { return m_center; }
    [[nodiscard]] int zoom() const noexcept { return m_zoom; }
    [[nodiscard]] QSizeF size() const noexcept { return m_size; }

    void setCenter(const geo::GeoPoint &c);
    void setZoom(int zoom, int max_zoom = kMaxZoom);
    void setSize(const QSizeF &size_px) { m_size = size_px; }

    /// The visible area in world pixels at the current zoom (x may be < 0 or
    /// beyond the world: the map repeats horizontally).
    [[nodiscard]] QRectF worldRect() const;
    /// Screen position of \p p; of its copies left and right of the
    /// antimeridian, the one nearest the centre.
    [[nodiscard]] QPointF toScreen(const geo::GeoPoint &p) const;
    [[nodiscard]] geo::GeoPoint toGeo(const QPointF &screen) const;

    /// Move the map by a drag of \p screen_delta (content follows the mouse).
    void panBy(const QPointF &screen_delta);
    /// Zoom to \p zoom keeping the point under \p anchor (screen) in place.
    void zoomAt(int zoom, const QPointF &anchor, int max_zoom = kMaxZoom);

    /// Tiles to fetch: the visible ones plus \p margin_tiles of look-ahead.
    [[nodiscard]] QList<TileId> wantedTiles(int margin_tiles = 1) const;

    /// Metres per screen pixel at the centre's latitude.
    [[nodiscard]] double metresPerPixel() const;

private:
    geo::GeoPoint m_center{.lat_deg = 50.0, .lon_deg = 10.0};
    int m_zoom = 5;
    QSizeF m_size{800.0, 600.0};
};

} // namespace jetsked::maps
