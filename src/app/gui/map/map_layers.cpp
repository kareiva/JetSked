// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/gui/map_layers.h"

#include "jetsked/core/maidenhead.h"

#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QStaticText>
#include <QTransform>

#include <algorithm>
#include <array>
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

QColor PlaneLayer::altitudeColor(double alt_m)
{
    // hue by altitude in feet, the usual ADS-B map scale (anchor points:
    // ground orange, 10 000 ft green, 40 000 ft violet)
    struct Anchor {
        double ft;
        double hue;
    };
    static constexpr std::array<Anchor, 8> kScale{{{.ft = 0.0, .hue = 20.0},
                                                   {.ft = 2'000.0, .hue = 32.5},
                                                   {.ft = 4'000.0, .hue = 43.0},
                                                   {.ft = 6'000.0, .hue = 54.0},
                                                   {.ft = 8'000.0, .hue = 72.0},
                                                   {.ft = 9'000.0, .hue = 85.0},
                                                   {.ft = 11'000.0, .hue = 140.0},
                                                   {.ft = 40'000.0, .hue = 300.0}}};
    const double ft = std::max(0.0, alt_m / 0.3048);
    double hue = kScale.back().hue;
    for (std::size_t i = 1; i < kScale.size(); ++i)
        if (ft <= kScale[i].ft) {
            const auto &lo = kScale[i - 1];
            const auto &hi = kScale[i];
            hue = lo.hue + ((hi.hue - lo.hue) * (ft - lo.ft) / (hi.ft - lo.ft));
            break;
        }
    return QColor::fromHslF(static_cast<float>(hue / 360.0), 0.88F, 0.44F);
}

QPainterPath PlaneLayer::silhouette(double length_px)
{
    // a swept-wing airliner, nose at the top; half outline, mirrored
    static constexpr std::array<QPointF, 11> kHalf{{{0.0, -12.0},
                                                    {1.4, -10.2},
                                                    {1.7, -3.5},
                                                    {11.5, 2.5},
                                                    {11.5, 4.6},
                                                    {1.7, 1.8},
                                                    {1.3, 7.6},
                                                    {5.0, 10.4},
                                                    {5.0, 11.8},
                                                    {0.9, 10.9},
                                                    {0.0, 12.0}}};
    const double k = length_px / 24.0;
    QPolygonF poly;
    for (const QPointF &pt : kHalf)
        poly << QPointF(pt.x() * k, pt.y() * k);
    for (auto it = kHalf.rbegin() + 1; it != kHalf.rend() - 1; ++it)
        poly << QPointF(-it->x() * k, it->y() * k);
    QPainterPath path;
    path.addPolygon(poly);
    path.closeSubpath();
    return path;
}

void PlaneLayer::paint(QPainter &p, const maps::Viewport &view) const
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF visible(QPointF(-30.0, -30.0), view.size() + QSizeF(60.0, 60.0));
    static const QPainterPath kShape = silhouette(26.0);
    QFont f = p.font();
    f.setPointSizeF(std::max(6.0, f.pointSizeF() - 1.0));
    p.setFont(f);
    if (f != m_labels_font) {
        m_labels.clear();
        m_labels_font = f;
    }
    const QTransform base = p.transform();
    const QPen outline(QColor(0, 0, 0, 210), 0.9);
    const auto draw = [&](const Plane &plane, bool selected) {
        const QPointF s = view.toScreen(plane.position);
        if (!visible.contains(s))
            return;
        if (plane.halo.isValid()) {
            QColor ring = plane.halo;
            ring.setAlpha(110);
            p.setPen(QPen(plane.halo, 2.0));
            p.setBrush(ring);
            p.drawEllipse(s, 17.0, 17.0);
        }
        if (selected) {
            // the tracked plane: a thick ring with a white edge, readable on any map style
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(255, 255, 255, 230), 6.0));
            p.drawEllipse(s, 21.0, 21.0);
            p.setPen(QPen(selectionColor(), 3.5));
            p.drawEllipse(s, 21.0, 21.0);
        }
        // rotated silhouette (setTransform: cheaper than save/restore per plane)
        p.setTransform(QTransform(base).translate(s.x(), s.y()).rotate(plane.heading_deg));
        p.setPen(outline);
        p.setBrush(plane.color);
        p.drawPath(kShape);
        p.setTransform(base);
        if (!plane.label.isEmpty()) {
            // dark text on a light box, readable on any map style; the text
            // is laid out once per label, not on every paint
            auto it = m_labels.find(plane.label);
            if (it == m_labels.end()) {
                QStaticText text(plane.label);
                text.setTextFormat(Qt::PlainText);
                text.prepare(QTransform(), f);
                it = m_labels.insert(plane.label, std::move(text));
            }
            const QSizeF size = it->size();
            const QRectF box(s + QPointF(selected ? 22.0 : 15.0, -size.height() / 2.0),
                             size + QSizeF(6.0, 0.0));
            p.setPen(selected ? QPen(selectionColor(), 1.5) : QPen(Qt::NoPen));
            p.setBrush(QColor(255, 255, 255, selected ? 235 : 190));
            p.drawRoundedRect(box, 3.0, 3.0);
            p.setPen(QColor(20, 20, 20));
            p.drawStaticText(box.topLeft() + QPointF(3.0, 0.0), *it);
        }
    };
    for (std::size_t i = 0; i < m_planes.size(); ++i)
        if (i != m_selected)
            draw(m_planes[i], false);
    if (m_selected)
        draw(m_planes[*m_selected], true); // on top of the others
    p.restore();
}

QColor PlaneLayer::selectionColor()
{
    return {0, 120, 255};
}

void PlaneLayer::setSelected(std::optional<std::size_t> index) noexcept
{
    m_selected = index && *index < m_planes.size() ? index : std::nullopt;
}

void PlaneLayer::setPlanes(std::vector<Plane> planes)
{
    m_planes = std::move(planes);
    m_selected.reset();
    // keep the laid-out labels still in use (most stay from one update to the next)
    QHash<QString, QStaticText> keep;
    for (const Plane &plane : m_planes)
        if (const auto it = m_labels.constFind(plane.label); it != m_labels.cend())
            keep.insert(plane.label, *it);
    m_labels = std::move(keep);
}

} // namespace jetsked::gui
