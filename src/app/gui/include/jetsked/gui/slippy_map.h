// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// The slippy map: tiles from a TileFetcher (in a worker thread, connected
// with queued signals), pan by dragging, zoom with the wheel or keys, overlay
// layers, and the provider's attribution, which is always visible
// (docs/map-providers.md) and opens the provider's copyright page on click.
// Replaces upstream's GMap.NET control.

#include "jetsked/gui/map_layers.h"
#include "jetsked/maps/provider.h"
#include "jetsked/maps/viewport.h"

#include <QCache>
#include <QImage>
#include <QList>
#include <QPoint>
#include <QTimer>
#include <QWidget>

#include <memory>
#include <optional>
#include <vector>

namespace jetsked::gui {

class SlippyMapWidget : public QWidget {
    Q_OBJECT
public:
    explicit SlippyMapWidget(QWidget *parent = nullptr);

    void setProvider(const maps::TileProvider &provider);
    [[nodiscard]] const maps::TileProvider &provider() const noexcept { return m_provider; }

    /// The current view, sized to the widget (also before it is first shown).
    [[nodiscard]] maps::Viewport viewport() const;
    void setCenter(const geo::GeoPoint &c);
    void setZoom(int zoom);

    /// Layers are drawn in the order added, above the tiles.
    void addLayer(std::shared_ptr<MapLayer> layer);
    void removeLayer(const std::shared_ptr<MapLayer> &layer);

    /// Where the attribution is drawn (widget coordinates).
    [[nodiscard]] QRect attributionRect() const;
    /// Number of decoded tiles held in memory.
    [[nodiscard]] int cachedTiles() const { return static_cast<int>(m_tiles.count()); }

    [[nodiscard]] QSize sizeHint() const override { return {800, 600}; }

    /// A tile from the fetcher; ignored if for another provider or undecodable.
    void setTile(quint32 provider, quint64 tile_key, const QByteArray &image);
    /// A tile already decoded (gui::TileDecoder, off the GUI thread).
    void setTileImage(quint32 provider, quint64 tile_key, const QImage &image);

Q_SIGNALS:
    /// The tiles the map needs now (TileId::key()); connect to TileFetcher::request.
    void tilesWanted(const QList<quint64> &tile_keys);
    void viewChanged();
    /// A click (not a drag) at \p position.
    void clicked(const jetsked::geo::GeoPoint &position);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void changed();
    /// Hidden widgets get no resize events; keep the view the widget's size.
    void syncSize();
    void zoomBy(int steps, const QPointF &anchor);
    /// The image for a tile, or a scaled part of a cached ancestor.
    [[nodiscard]] std::optional<std::pair<QImage, QRectF>> imageFor(const maps::TileId &id) const;
    void paintAttribution(QPainter &p) const;

    maps::TileProvider m_provider;
    maps::Viewport m_view;
    QCache<quint64, QImage> m_tiles;
    std::vector<std::shared_ptr<MapLayer>> m_layers;
    QTimer m_request_timer; ///< coalesces tile requests while panning
    std::optional<QPointF> m_drag_from;
    QPointF m_press_at;
    bool m_dragged = false;
    double m_wheel_accum = 0.0;
};

} // namespace jetsked::gui
