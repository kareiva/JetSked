// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// Overlay layers drawn on the slippy map above the tiles: the Maidenhead
// locator grid, propagation paths and planes. Layers only draw the plain data
// they are given; nothing is computed on the GUI thread.

#include "jetsked/core/geo.h"
#include "jetsked/maps/viewport.h"

#include <QColor>
#include <QFont>
#include <QHash>
#include <QPainterPath>
#include <QStaticText>
#include <QString>

#include <cstddef>
#include <optional>
#include <vector>

class QPainter;

namespace jetsked::gui {

class MapLayer {
public:
    MapLayer() = default;
    virtual ~MapLayer() = default;
    MapLayer(const MapLayer &) = default;
    MapLayer &operator=(const MapLayer &) = default;
    MapLayer(MapLayer &&) = default;
    MapLayer &operator=(MapLayer &&) = default;

    virtual void paint(QPainter &p, const maps::Viewport &view) const = 0;

    void setVisible(bool v) noexcept { m_visible = v; }
    [[nodiscard]] bool isVisible() const noexcept { return m_visible; }

private:
    bool m_visible = true;
};

/// Maidenhead grid: fields (20°×10°) when zoomed out, squares (2°×1°) and
/// subsquares (5′×2.5′) as the map zooms in, with labels.
class LocatorGridLayer : public MapLayer {
public:
    void paint(QPainter &p, const maps::Viewport &view) const override;
    /// The locator precision drawn at \p zoom: 1 (fields), 2 (squares) or 3.
    [[nodiscard]] static int pairsForZoom(int zoom) noexcept;
};

/// Lines between stations, drawn as great circles.
class PathLayer : public MapLayer {
public:
    struct Path {
        geo::GeoPoint from;
        geo::GeoPoint to;
        QColor color = QColor(200, 0, 0);
        double width_px = 2.0;
        QString label; ///< drawn next to the far end
    };
    void setPaths(std::vector<Path> paths) { m_paths = std::move(paths); }
    [[nodiscard]] const std::vector<Path> &paths() const noexcept { return m_paths; }
    void paint(QPainter &p, const maps::Viewport &view) const override;

private:
    std::vector<Path> m_paths;
};

/// Planes as airliner silhouettes pointing along their direction of travel,
/// filled by altitude (like tar1090's colour scale), with a halo for planes
/// that are useful on the shown path, and a label.
class PlaneLayer : public MapLayer {
public:
    struct Plane {
        geo::GeoPoint position;
        double heading_deg = 0.0; ///< direction of travel, 0 = north
        QString label;
        QColor color = QColor(30, 30, 30); ///< fill; see altitudeColor()
        QColor halo;                       ///< invalid: no halo
    };
    /// Fill colour for a plane at \p alt_m: orange near the ground, through
    /// yellow and green, to blue and violet at cruise level.
    [[nodiscard]] static QColor altitudeColor(double alt_m);
    /// The silhouette, nose up (north), about \p length_px long, centred on 0/0.
    [[nodiscard]] static QPainterPath silhouette(double length_px);
    /// New planes; the selection is cleared (it indexes the old ones).
    void setPlanes(std::vector<Plane> planes);
    [[nodiscard]] const std::vector<Plane> &planes() const noexcept { return m_planes; }
    /// Highlight planes()[\p index] (the tracked plane), drawn on top with a
    /// ring; nullopt or an index out of range: none.
    void setSelected(std::optional<std::size_t> index) noexcept;
    [[nodiscard]] std::optional<std::size_t> selected() const noexcept { return m_selected; }
    /// The ring around the selected plane.
    [[nodiscard]] static QColor selectionColor();
    void paint(QPainter &p, const maps::Viewport &view) const override;

private:
    std::vector<Plane> m_planes;
    std::optional<std::size_t> m_selected;
    // labels laid out for m_labels_font (GUI thread only, like paint())
    mutable QHash<QString, QStaticText> m_labels;
    mutable QFont m_labels_font;
};

/// Points along the great circle from \p a to \p b, about every \p step_km.
[[nodiscard]] std::vector<geo::GeoPoint> greatCirclePoints(const geo::GeoPoint &a, const geo::GeoPoint &b,
                                                           double step_km = 20.0);

} // namespace jetsked::gui
