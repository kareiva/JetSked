// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/maps/viewport.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace jetsked::maps {

Viewport::Viewport(const geo::GeoPoint &center, int zoom, const QSizeF &size_px) : m_size(size_px)
{
    setCenter(center);
    setZoom(zoom);
}

void Viewport::setCenter(const geo::GeoPoint &c)
{
    // normalise through world pixels (clamps latitude, wraps longitude)
    m_center = fromWorldPx(toWorldPx(c, m_zoom), m_zoom);
}

void Viewport::setZoom(int zoom, int max_zoom)
{
    m_zoom = std::clamp(zoom, 0, std::min(max_zoom, kMaxZoom));
}

QRectF Viewport::worldRect() const
{
    const QPointF c = toWorldPx(m_center, m_zoom);
    return {c.x() - m_size.width() / 2.0, c.y() - m_size.height() / 2.0, m_size.width(), m_size.height()};
}

QPointF Viewport::toScreen(const geo::GeoPoint &p) const
{
    const double world = worldSizePx(m_zoom);
    const QPointF c = toWorldPx(m_center, m_zoom);
    const QPointF w = toWorldPx(p, m_zoom);
    double dx = w.x() - c.x();
    dx -= world * std::round(dx / world);
    return {m_size.width() / 2.0 + dx, m_size.height() / 2.0 + (w.y() - c.y())};
}

geo::GeoPoint Viewport::toGeo(const QPointF &screen) const
{
    const QRectF r = worldRect();
    return fromWorldPx(r.topLeft() + screen, m_zoom);
}

void Viewport::panBy(const QPointF &screen_delta)
{
    const QPointF c = toWorldPx(m_center, m_zoom) - screen_delta;
    const double world = worldSizePx(m_zoom);
    m_center = fromWorldPx({c.x(), std::clamp(c.y(), 0.0, world)}, m_zoom);
}

void Viewport::zoomAt(int zoom, const QPointF &anchor, int max_zoom)
{
    const geo::GeoPoint under = toGeo(anchor);
    setZoom(zoom, max_zoom);
    // put `under` back below the anchor
    const QPointF moved = toScreen(under);
    panBy(anchor - moved);
}

QList<TileId> Viewport::wantedTiles(int margin_tiles) const
{
    return tilesFor(worldRect(), m_zoom, margin_tiles);
}

double Viewport::metresPerPixel() const
{
    constexpr double kEquatorM = 40'075'016.686;
    return kEquatorM * std::cos(m_center.lat_deg * std::numbers::pi / 180.0) / worldSizePx(m_zoom);
}

} // namespace jetsked::maps
