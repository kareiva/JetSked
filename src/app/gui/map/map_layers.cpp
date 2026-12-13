// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/gui/map_layers.h"

#include "jetsked/core/maidenhead.h"

#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace jetsked::gui {

namespace {

/// Draw a polyline, breaking it where it jumps across the antimeridian.
void drawGeoLine(QPainter &p, const maps::Viewport &view, const std::vector<geo::GeoPoint> &pts)
{
    QPolygonF run;
    const double half = view.size().width();
    for (const auto &g : pts) {
        const QPointF s = view.toScreen(g);
        if (!run.isEmpty() && std::abs(s.x() - run.back().x()) > half) {
            p.drawPolyline(run);
            run.clear();
        }
        run.push_back(s);
    }
    if (run.size() > 1)
        p.drawPolyline(run);
}

} // namespace

std::vector<geo::GeoPoint> greatCirclePoints(const geo::GeoPoint &a, const geo::GeoPoint &b, double step_km)
{
    const double d = geo::distanceKm(a, b);
    const double bearing = geo::bearingDeg(a, b);
    const int n = std::clamp(static_cast<int>(std::ceil(d / std::max(step_km, 0.1))), 1, 2000);
    std::vector<geo::GeoPoint> out;
    out.reserve(static_cast<std::size_t>(n) + 1);
    out.push_back(a);
    for (int i = 1; i < n; ++i)
        out.push_back(geo::destinationPoint(a, bearing, d * i / n));
    out.push_back(b);
    return out;
}

int LocatorGridLayer::pairsForZoom(int zoom) noexcept
{
    if (zoom <= 4)
        return 1;
    if (zoom <= 9)
        return 2;
    return 3;
}

void LocatorGridLayer::paint(QPainter &p, const maps::Viewport &view) const
{
    const int pairs = pairsForZoom(view.zoom());
    const double dlon = pairs == 1 ? 20.0 : pairs == 2 ? 2.0 : 2.0 / 24.0;
    const double dlat = dlon / 2.0;
    const QSizeF size = view.size();
    const geo::GeoPoint tl = view.toGeo({0.0, 0.0});
    const geo::GeoPoint br = view.toGeo({size.width(), size.height()});
    // the visible longitude span (may wrap): walk from the left edge
    const double span = std::min(360.0, size.width() * 360.0 / maps::worldSizePx(view.zoom()));
    const double lon0 = std::floor((tl.lon_deg + 180.0) / dlon) * dlon - 180.0;
    const double lat0 = std::floor((br.lat_deg + 90.0) / dlat) * dlat - 90.0;

    p.save();
    QPen pen(QColor(90, 90, 160, 160));
    pen.setWidthF(1.0);
    p.setPen(pen);
    QFont f = p.font();
    f.setPointSizeF(std::max(6.0, f.pointSizeF() - 1.0));
    p.setFont(f);
    // integer cell counters (no floating-point loop variables)
    const int cols = static_cast<int>(std::ceil((tl.lon_deg + span + dlon - lon0) / dlon)) + 1;
    const int rows = static_cast<int>(std::ceil((tl.lat_deg + dlat - lat0) / dlat)) + 1;
    for (int i = 0; i < cols; ++i) {
        const double lon = lon0 + i * dlon;
        const double x = view.toScreen({.lat_deg = 0.0, .lon_deg = lon}).x();
        p.drawLine(QPointF(x, 0.0), QPointF(x, size.height()));
    }
    for (int j = 0; j < rows; ++j) {
        const double lat = lat0 + j * dlat;
        const double y = view.toScreen({.lat_deg = lat, .lon_deg = view.center().lon_deg}).y();
        p.drawLine(QPointF(0.0, y), QPointF(size.width(), y));
    }
    // labels at the cells' centres, only when there is room for them
    const double cell_px = dlon / 360.0 * maps::worldSizePx(view.zoom());
    if (cell_px >= 40.0) {
        p.setPen(QColor(60, 60, 130, 200));
        for (int i = 0; i < cols; ++i)
            for (int j = 0; j < rows; ++j) {
                const double lon = lon0 + i * dlon;
                const double lat = lat0 + j * dlat;
                const geo::GeoPoint c{.lat_deg = std::clamp(lat + dlat / 2.0, -89.9, 89.9),
                                      .lon_deg = std::remainder(lon + dlon / 2.0, 360.0)};
                const auto loc = maidenhead::fromLatLon(c, false, pairs);
                if (!loc)
                    continue;
                const QPointF s = view.toScreen(c);
                const QString text = QString::fromStdString(*loc);
                const QRectF box(s.x() - 40.0, s.y() - 8.0, 80.0, 16.0);
                p.drawText(box, Qt::AlignCenter, text);
            }
    }
    p.restore();
}

void PathLayer::paint(QPainter &p, const maps::Viewport &view) const
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    for (const Path &path : m_paths) {
        QPen pen(path.color);
        pen.setWidthF(path.width_px);
        p.setPen(pen);
        drawGeoLine(p, view, greatCirclePoints(path.from, path.to));
        p.setBrush(path.color);
        for (const auto &end : {path.from, path.to})
            p.drawEllipse(view.toScreen(end), 3.5, 3.5);
        if (!path.label.isEmpty())
            p.drawText(view.toScreen(path.to) + QPointF(6.0, -6.0), path.label);
    }
    p.restore();
}

void PlaneLayer::paint(QPainter &p, const maps::Viewport &view) const
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF visible(QPointF(-20.0, -20.0), view.size() + QSizeF(40.0, 40.0));
    for (const Plane &plane : m_planes) {
        const QPointF s = view.toScreen(plane.position);
        if (!visible.contains(s))
            continue;
        p.save();
        p.translate(s);
        p.rotate(plane.track_deg);
        QPolygonF arrow;
        arrow << QPointF(0.0, -9.0) << QPointF(6.0, 7.0) << QPointF(0.0, 3.0) << QPointF(-6.0, 7.0);
        p.setPen(QPen(Qt::white, 1.0));
        p.setBrush(plane.color);
        p.drawPolygon(arrow);
        p.restore();
        if (!plane.label.isEmpty()) {
            p.setPen(plane.color);
            p.drawText(s + QPointF(9.0, 4.0), plane.label);
        }
    }
    p.restore();
}

} // namespace jetsked::gui
