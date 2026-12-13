// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/gui/elevation_chart.h"

#include "jetsked/core/propagation_math.h"

#include <QAreaSeries>
#include <QChart>
#include <QCursor>
#include <QLegend>
#include <QLineSeries>
#include <QPainter>
#include <QScatterSeries>
#include <QToolTip>
#include <QValueAxis>

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace jetsked::gui {

namespace {

/// Upstream's fixed upper limit of the path chart (MapDlg.cs:InitializeCharts, Path_Y.Maximum).
constexpr double kPathChartTopM = 20000.0;

/// port of AirScout/MapDlg.cs:GetMinH: the higher of the two station
/// minimums, capped at the highest plane altitude.
double minH(double max_alt_m, double h1_m, double h2_m)
{
    const double m = std::max(h1_m, h2_m);
    return m <= max_alt_m ? m : max_alt_m;
}

QLineSeries *lineSeries(const QString &name, const QColor &color, qreal width, Qt::PenStyle style)
{
    auto *s = new QLineSeries; // owned by the chart once added
    s->setName(name);
    s->setPen(QPen(color, width, style));
    return s;
}

} // namespace

// port of AirScout/MapDlg.cs:UpdateCharts (the data part)
PathProfile makePathProfile(const elevation::ElevationPath &terrain, const propagation::PropagationPath &path,
                            double max_alt_m)
{
    PathProfile out;
    out.distance_km = path.distanceKm();
    out.max_alt_m = max_alt_m;
    out.valid = terrain.valid && path.isValid();
    const auto &ends = path.endpoints();
    const auto &settings = path.settings();
    out.h1_m = ends.h1_m;
    out.h2_m = ends.h2_m;
    const double dist = out.distance_km;
    const double radius = settings.radius_km;

    const std::vector<double> epoints = terrain.infoPoints();
    out.terrain.reserve(static_cast<qsizetype>(epoints.size()));
    out.f1_clearance.reserve(static_cast<qsizetype>(epoints.size()));
    for (std::size_t i = 0; i < epoints.size(); ++i) {
        const auto d = static_cast<double>(i);
        out.terrain.append({d, epoints[i]});
        // the obstacle the station lines must clear (as in the eps-min loop)
        const double f1 =
            dist > 0.0 ? propagation::f1RadiusM(settings.qrg_ghz, d, std::max(0.0, dist - d)) : 0.0;
        out.f1_clearance.append({d, epoints[i] + (std::isfinite(f1) ? f1 * settings.f1_clearance : 0.0)});
    }

    // Upstream computes the line of sight with the true earth radius
    // (LatLon.Earth.Radius) but the station lines with the effective one; the
    // effective radius is used for both here (deviation D60).
    const double eps_los = propagation::epsilonFromHeights(ends.h1_m, dist, ends.h2_m, radius);
    for (const auto &p : path.infoPoints()) {
        out.min_h1.append({p.dist_km, p.h1_m});
        out.min_h2.append({p.dist_km, p.h2_m});
        out.min_h.append({p.dist_km, minH(max_alt_m, p.h1_m, p.h2_m)});
        out.line_of_sight.append(
            {p.dist_km, propagation::heightFromEpsilon(ends.h1_m, p.dist_km, eps_los, radius)});
    }
    return out;
}

ElevationChart::ElevationChart(QWidget *parent) : QChartView(parent)
{
    auto *chart = new QChart; // owned by the view
    chart->setMargins(QMargins(4, 4, 4, 4));
    chart->legend()->setAlignment(Qt::AlignTop);

    m_terrain_line = new QLineSeries(chart);
    m_terrain_base = new QLineSeries(chart);
    m_terrain = new QAreaSeries(m_terrain_line, m_terrain_base);
    m_terrain->setName(tr("Terrain"));
    m_terrain->setPen(QPen(QColor(0x6b, 0x4f, 0x2a), 1.0));
    m_terrain->setBrush(QColor(0xc8, 0xa8, 0x6b));

    m_common_upper = new QLineSeries(chart);
    m_common_lower = new QLineSeries(chart);
    m_common = new QAreaSeries(m_common_upper, m_common_lower);
    m_common->setName(tr("Visible to both"));
    m_common->setPen(Qt::NoPen);
    m_common->setBrush(QColor(0xd0, 0x7a, 0xd0, 0x90));

    m_min_h1 = lineSeries(tr("Lowest altitude seen by station 1"), Qt::red, 2.0, Qt::SolidLine);
    m_min_h2 =
        lineSeries(tr("Lowest altitude seen by station 2"), QColor(0xff, 0xd7, 0x00), 2.0, Qt::SolidLine);
    m_max_alt = lineSeries(tr("Highest plane altitude"), Qt::darkBlue, 2.0, Qt::DotLine);
    m_los = lineSeries(tr("Line of sight"), Qt::black, 2.0, Qt::SolidLine);
    m_f1 = lineSeries(tr("Fresnel clearance"), QColor(0x30, 0x60, 0xc0), 1.5, Qt::DashLine);

    m_planes_hi = new QScatterSeries;
    m_planes_hi->setName(tr("Planes high enough"));
    m_planes_hi->setMarkerShape(QScatterSeries::MarkerShapeRectangle);
    m_planes_hi->setMarkerSize(9.0);
    m_planes_hi->setColor(Qt::magenta);
    m_planes_lo = new QScatterSeries;
    m_planes_lo->setName(tr("Planes too low"));
    m_planes_lo->setMarkerShape(QScatterSeries::MarkerShapeRectangle);
    m_planes_lo->setMarkerSize(9.0);
    m_planes_lo->setColor(Qt::gray);

    m_axis_x = new QValueAxis;
    m_axis_x->setTitleText(tr("Distance [km]"));
    m_axis_x->setLabelFormat(QStringLiteral("%.0f"));
    m_axis_y = new QValueAxis;
    m_axis_y->setTitleText(tr("Height [m]"));
    m_axis_y->setLabelFormat(QStringLiteral("%.0f"));
    chart->addAxis(m_axis_x, Qt::AlignBottom);
    chart->addAxis(m_axis_y, Qt::AlignLeft);

    // drawing order: areas first, markers last
    for (QAbstractSeries *s : std::initializer_list<QAbstractSeries *>{
             m_common, m_terrain, m_f1, m_min_h1, m_min_h2, m_max_alt, m_los, m_planes_lo, m_planes_hi}) {
        chart->addSeries(s);
        s->attachAxis(m_axis_x);
        s->attachAxis(m_axis_y);
    }
    const auto tooltip = [this](const QPointF &point, bool state) {
        if (!state) {
            QToolTip::hideText();
            return;
        }
        QString name;
        for (const auto &p : m_planes)
            if (p.dist_km == point.x() && p.alt_m == point.y())
                name = p.label;
        QToolTip::showText(
            QCursor::pos(),
            tr("%1: %2 m at %3 km").arg(name).arg(point.y(), 0, 'f', 0).arg(point.x(), 0, 'f', 1), this);
    };
    connect(m_planes_hi, &QScatterSeries::hovered, this, tooltip);
    connect(m_planes_lo, &QScatterSeries::hovered, this, tooltip);

    const QChart *placeholder = this->chart();
    setChart(chart); // the view releases, but does not delete, the chart it made itself
    delete placeholder;
    setRenderHint(QPainter::Antialiasing);
    setMinimumHeight(160);
    applyView();
}

void ElevationChart::setProfile(const PathProfile &profile)
{
    m_profile = profile;
    double low = 0.0;
    for (const auto &p : profile.terrain)
        low = std::min(low, p.y());
    QList<QPointF> base;
    base.reserve(profile.terrain.size());
    for (const auto &p : profile.terrain)
        base.append({p.x(), low});
    m_terrain_line->replace(profile.terrain);
    m_terrain_base->replace(base);

    QList<QPointF> top;
    top.reserve(profile.min_h.size());
    for (const auto &p : profile.min_h)
        top.append({p.x(), profile.max_alt_m});
    m_common_upper->replace(top);
    m_common_lower->replace(profile.min_h);
    m_max_alt->replace(top);
    m_min_h1->replace(profile.min_h1);
    m_min_h2->replace(profile.min_h2);
    m_los->replace(profile.line_of_sight);
    m_f1->replace(profile.f1_clearance);
    setPlanes({});
    applyView();
}

void ElevationChart::setStationLabels(const QString &call1, const QString &call2)
{
    m_call1 = call1;
    m_call2 = call2;
    viewport()->update();
}

void ElevationChart::setPlanes(std::span<const PlaneMarker> planes)
{
    m_planes.assign(planes.begin(), planes.end());
    QList<QPointF> hi;
    QList<QPointF> lo;
    for (const auto &p : planes)
        (p.above_min_h ? hi : lo).append({p.dist_km, p.alt_m});
    m_planes_hi->replace(hi);
    m_planes_lo->replace(lo);
}

void ElevationChart::clear()
{
    setProfile({});
    m_call1.clear();
    m_call2.clear();
    viewport()->update();
}

void ElevationChart::setView(View view)
{
    m_view = view;
    applyView();
}

void ElevationChart::applyView()
{
    const bool path = m_view == View::Path;
    m_common->setVisible(path);
    m_min_h1->setVisible(path);
    m_min_h2->setVisible(path);
    m_max_alt->setVisible(path);
    m_planes_hi->setVisible(path);
    m_planes_lo->setVisible(path);
    m_los->setVisible(!path);
    m_f1->setVisible(!path);

    m_axis_x->setRange(0.0, m_profile.distance_km > 0.0 ? m_profile.distance_km : 1.0);
    double low = 0.0;
    double high = 0.0;
    for (const auto &p : m_profile.terrain) {
        low = std::min(low, p.y());
        high = std::max(high, p.y());
    }
    if (path) {
        high = std::max(kPathChartTopM, m_profile.max_alt_m * 1.1);
    } else {
        // upstream: highest terrain + 10 %; the antennas and the clearance
        // line are kept in view as well
        for (const auto &p : m_profile.f1_clearance)
            high = std::max(high, p.y());
        high = std::max({high, m_profile.h1_m, m_profile.h2_m});
        high += (high - low) * 0.1;
    }
    if (!(high > low))
        high = low + 100.0;
    m_axis_y->setRange(low, high);
}

void ElevationChart::drawForeground(QPainter *painter, const QRectF &rect)
{
    QChartView::drawForeground(painter, rect);
    if (m_call1.isEmpty() && m_call2.isEmpty())
        return;
    // the callsigns, written upwards just inside both ends (upstream pv_Path_Paint)
    const QRectF plot = chart()->plotArea();
    painter->save();
    QFont font = painter->font();
    font.setBold(true);
    painter->setFont(font);
    painter->setPen(palette().color(QPalette::Text));
    const qreal line = painter->fontMetrics().height();
    const auto label = [&](const QString &text, qreal x) {
        painter->save();
        painter->translate(x, plot.center().y());
        painter->rotate(-90.0);
        painter->drawText(QRectF(-plot.height() / 2.0, 0.0, plot.height(), line), Qt::AlignCenter, text);
        painter->restore();
    };
    label(m_call1, plot.left() + 2.0);
    label(m_call2, plot.right() - line - 2.0);
    painter->restore();
}

} // namespace jetsked::gui
