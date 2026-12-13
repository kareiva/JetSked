// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The path chart: terrain profile between two stations with the lowest
// aircraft altitudes each station can see, the zone both can see, the direct
// line of sight and the Fresnel clearance. Replaces upstream's two OxyPlot
// charts (MapDlg.cs:InitializeCharts / UpdateCharts, pm_Path and
// pm_Elevation).
//
// Like upstream, heights are metres above sea level plotted over a straight
// distance axis: the terrain is drawn as is, and the Earth's curvature (with
// the path's effective radius) is in the station lines and the line of sight,
// which come from HeightFromEpsilon. A line of sight therefore sags towards
// the middle of a long path.
//
// The data is prepared by makePathProfile(), which needs no widgets and
// belongs on a worker thread; the widget only draws what it is given.

#include "jetsked/elevation/elevation_path.h"
#include "jetsked/propagation/propagation_path.h"

#include <QChartView>
#include <QList>
#include <QPointF>
#include <QSize>
#include <QString>

#include <cstdint>
#include <span>
#include <vector>

QT_BEGIN_NAMESPACE
class QAreaSeries;
class QLineSeries;
class QScatterSeries;
class QValueAxis;
QT_END_NAMESPACE

namespace jetsked::gui {

/// Everything the chart draws, x in km from station 1, y in m above sea level.
struct PathProfile {
    double distance_km = 0.0;
    double max_alt_m = 0.0;       ///< highest plane altitude considered (Planes_MaxAlt)
    QList<QPointF> terrain;       ///< one point per km (ElevationPath::infoPoints)
    QList<QPointF> f1_clearance;  ///< terrain + F1 radius × required clearance
    QList<QPointF> min_h1;        ///< lowest altitude station 1 sees (Min_H1)
    QList<QPointF> min_h2;        ///< lowest altitude station 2 sees (Min_H2)
    QList<QPointF> min_h;         ///< lowest altitude both see, capped at max_alt_m (GetMinH)
    QList<QPointF> line_of_sight; ///< straight line between the two antennas (LOS)
    double h1_m = 0.0;            ///< antenna of station 1 above sea level
    double h2_m = 0.0;            ///< antenna of station 2 above sea level
    bool valid = true;            ///< false if some terrain data was missing (D16)

    [[nodiscard]] bool empty() const noexcept { return terrain.isEmpty(); }
};

/// Build the chart data. Cheap but not free (one point per km): call it where
/// the paths are computed, not on the GUI thread.
[[nodiscard]] PathProfile makePathProfile(const elevation::ElevationPath &terrain,
                                          const propagation::PropagationPath &path, double max_alt_m);

/// A plane at its crossing with the path.
struct PlaneMarker {
    QString label;        ///< callsign or hex
    double dist_km = 0.0; ///< crossing, from station 1
    double alt_m = 0.0;
    bool above_min_h = false; ///< high enough to be seen by both (Planes_Hi vs Planes_Lo)
};

class ElevationChart : public QChartView {
    Q_OBJECT
public:
    /// Path: full altitude range with the station lines and the common zone
    /// (upstream pm_Path). Terrain: zoomed to the terrain with the line of
    /// sight and the Fresnel clearance (upstream pm_Elevation).
    enum class View : std::uint8_t { Path, Terrain };

    explicit ElevationChart(QWidget *parent = nullptr);

    /// Fixed, not QGraphicsView's scene size: that follows the view's own
    /// size, so a dock around the chart kept growing after start-up.
    [[nodiscard]] QSize sizeHint() const override { return {640, 220}; }
    [[nodiscard]] QSize minimumSizeHint() const override { return {240, 160}; }

    void setProfile(const PathProfile &profile);
    /// Callsigns written at the two ends of the chart.
    void setStationLabels(const QString &call1, const QString &call2);
    void setPlanes(std::span<const PlaneMarker> planes);
    void clear();

    void setView(View view);
    [[nodiscard]] View view() const noexcept { return m_view; }

    // For tests and for the main window's tooltips.
    [[nodiscard]] QAreaSeries *terrainSeries() const noexcept { return m_terrain; }
    [[nodiscard]] QLineSeries *minH1Series() const noexcept { return m_min_h1; }
    [[nodiscard]] QLineSeries *minH2Series() const noexcept { return m_min_h2; }
    [[nodiscard]] QAreaSeries *commonZoneSeries() const noexcept { return m_common; }
    [[nodiscard]] QLineSeries *maxAltSeries() const noexcept { return m_max_alt; }
    [[nodiscard]] QLineSeries *lineOfSightSeries() const noexcept { return m_los; }
    [[nodiscard]] QLineSeries *f1Series() const noexcept { return m_f1; }
    [[nodiscard]] QScatterSeries *planesHighSeries() const noexcept { return m_planes_hi; }
    [[nodiscard]] QScatterSeries *planesLowSeries() const noexcept { return m_planes_lo; }
    [[nodiscard]] QValueAxis *axisX() const noexcept { return m_axis_x; }
    [[nodiscard]] QValueAxis *axisY() const noexcept { return m_axis_y; }

protected:
    void drawForeground(QPainter *painter, const QRectF &rect) override;

private:
    void applyView();

    PathProfile m_profile;
    std::vector<PlaneMarker> m_planes;
    QString m_call1;
    QString m_call2;
    View m_view = View::Path;

    QLineSeries *m_terrain_line = nullptr;
    QLineSeries *m_terrain_base = nullptr;
    QAreaSeries *m_terrain = nullptr;
    QLineSeries *m_common_upper = nullptr;
    QLineSeries *m_common_lower = nullptr;
    QAreaSeries *m_common = nullptr;
    QLineSeries *m_min_h1 = nullptr;
    QLineSeries *m_min_h2 = nullptr;
    QLineSeries *m_max_alt = nullptr;
    QLineSeries *m_los = nullptr;
    QLineSeries *m_f1 = nullptr;
    QScatterSeries *m_planes_hi = nullptr;
    QScatterSeries *m_planes_lo = nullptr;
    QValueAxis *m_axis_x = nullptr;
    QValueAxis *m_axis_y = nullptr;
};

} // namespace jetsked::gui
