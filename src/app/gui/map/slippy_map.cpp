// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/gui/slippy_map.h"

#include "jetsked/gui/tile_decoder.h"

#include <QDesktopServices>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QUrl>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace jetsked::gui {

namespace {
constexpr int kMemoryTiles = 400;   ///< decoded tiles kept (about 100 MB at most)
constexpr int kAncestorLevels = 4;  ///< how far up to look for a stand-in tile
constexpr double kClickSlackPx = 4; ///< a press moved less than this is a click
} // namespace

SlippyMapWidget::SlippyMapWidget(QWidget *parent)
    : QWidget(parent), m_provider(maps::builtinProviders().front()), m_tiles(kMemoryTiles)
{
    setMouseTracking(false);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    m_view.setSize(size());
    m_request_timer.setSingleShot(true);
    m_request_timer.setInterval(50);
    connect(&m_request_timer, &QTimer::timeout, this, [this] {
        syncSize();
        QList<quint64> keys;
        for (const auto &id : m_view.wantedTiles(1))
            keys.push_back(id.key());
        Q_EMIT tilesWanted(keys);
    });
}

maps::Viewport SlippyMapWidget::viewport() const
{
    maps::Viewport v = m_view;
    v.setSize(size());
    return v;
}

void SlippyMapWidget::syncSize()
{
    if (m_view.size() != QSizeF(size()))
        m_view.setSize(size());
}

void SlippyMapWidget::setProvider(const maps::TileProvider &provider)
{
    m_provider = provider;
    m_tiles.clear();
    m_view.setZoom(m_view.zoom(), m_provider.max_zoom);
    changed();
}

void SlippyMapWidget::setCenter(const geo::GeoPoint &c)
{
    m_view.setCenter(c);
    changed();
}

void SlippyMapWidget::setZoom(int zoom)
{
    m_view.setZoom(zoom, m_provider.max_zoom);
    changed();
}

void SlippyMapWidget::addLayer(std::shared_ptr<MapLayer> layer)
{
    if (layer)
        m_layers.push_back(std::move(layer));
    update();
}

void SlippyMapWidget::removeLayer(const std::shared_ptr<MapLayer> &layer)
{
    std::erase(m_layers, layer);
    update();
}

void SlippyMapWidget::changed()
{
    syncSize();
    m_request_timer.start();
    update();
    Q_EMIT viewChanged();
}

void SlippyMapWidget::setTile(quint32 provider, quint64 tile_key, const QByteArray &image)
{
    if (provider != static_cast<quint32>(m_provider.id))
        return;
    setTileImage(provider, tile_key, TileDecoder::decode(image));
}

void SlippyMapWidget::setTileImage(quint32 provider, quint64 tile_key, const QImage &image)
{
    if (provider != static_cast<quint32>(m_provider.id) || image.isNull())
        return;
    m_tiles.insert(tile_key, new QImage(image)); // QCache owns it; shares the pixels
    update();
}

std::optional<std::pair<QImage, QRectF>> SlippyMapWidget::imageFor(const maps::TileId &id) const
{
    if (const QImage *img = m_tiles.object(id.key()))
        return std::pair{*img, QRectF(0.0, 0.0, img->width(), img->height())};
    // a lower-zoom tile scaled up while the real one loads
    maps::TileId a = id;
    for (int level = 1; level <= kAncestorLevels && a.zoom > 0; ++level) {
        a = a.parent();
        if (const QImage *img = m_tiles.object(a.key())) {
            const int parts = maps::tilesPerAxis(level); // 2^level
            const double w = static_cast<double>(img->width()) / parts;
            const double h = static_cast<double>(img->height()) / parts;
            const int ox = id.x - a.x * parts;
            const int oy = id.y - a.y * parts;
            return std::pair{*img, QRectF(ox * w, oy * h, w, h)};
        }
    }
    return std::nullopt;
}

void SlippyMapWidget::paintEvent(QPaintEvent * /*event*/)
{
    syncSize();
    QPainter p(this);
    p.fillRect(rect(), QColor(220, 224, 228));
    const int zoom = m_view.zoom();
    const int n = maps::tilesPerAxis(zoom);
    const QRectF world = m_view.worldRect();
    const int tx0 = static_cast<int>(std::floor(world.left() / maps::kTileSize));
    const int tx1 = static_cast<int>(std::floor(world.right() / maps::kTileSize));
    const int ty0 = std::max(0, static_cast<int>(std::floor(world.top() / maps::kTileSize)));
    const int ty1 = std::min(n - 1, static_cast<int>(std::floor(world.bottom() / maps::kTileSize)));
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    for (int ty = ty0; ty <= ty1; ++ty)
        for (int tx = tx0; tx <= tx1; ++tx) {
            const maps::TileId id{.zoom = zoom, .x = ((tx % n) + n) % n, .y = ty};
            const QRectF target(tx * maps::kTileSize - world.left(), ty * maps::kTileSize - world.top(),
                                maps::kTileSize, maps::kTileSize);
            if (const auto img = imageFor(id))
                p.drawImage(target, img->first, img->second);
        }
    for (const auto &layer : m_layers)
        if (layer->isVisible())
            layer->paint(p, m_view);
    paintAttribution(p);
}

QRect SlippyMapWidget::attributionRect() const
{
    const QFontMetrics fm(font());
    const QString text = m_provider.attribution.isEmpty() ? tr("Map data") : m_provider.attribution;
    const int w = std::min(width(), fm.horizontalAdvance(text) + 12);
    const int h = fm.height() + 6;
    return {width() - w, height() - h, w, h};
}

void SlippyMapWidget::paintAttribution(QPainter &p) const
{
    const QRect r = attributionRect();
    p.fillRect(r, QColor(255, 255, 255, 210));
    p.setPen(QColor(40, 40, 40));
    const QString text = m_provider.attribution.isEmpty() ? tr("Map data") : m_provider.attribution;
    p.drawText(r.adjusted(6, 0, -6, 0), Qt::AlignVCenter | Qt::AlignRight, text);
}

void SlippyMapWidget::resizeEvent(QResizeEvent * /*event*/)
{
    m_view.setSize(size());
    changed();
}

void SlippyMapWidget::mousePressEvent(QMouseEvent *event)
{
    syncSize();
    if (event->button() != Qt::LeftButton)
        return;
    if (attributionRect().contains(event->position().toPoint())) {
        if (!m_provider.attribution_url.isEmpty())
            QDesktopServices::openUrl(QUrl(m_provider.attribution_url));
        return;
    }
    m_drag_from = event->position();
    m_press_at = event->position();
    m_dragged = false;
    setCursor(Qt::ClosedHandCursor);
}

void SlippyMapWidget::mouseMoveEvent(QMouseEvent *event)
{
    syncSize();
    if (!m_drag_from)
        return;
    const QPointF delta = event->position() - *m_drag_from;
    m_drag_from = event->position();
    if ((event->position() - m_press_at).manhattanLength() > kClickSlackPx)
        m_dragged = true;
    m_view.panBy(delta);
    changed();
}

void SlippyMapWidget::mouseReleaseEvent(QMouseEvent *event)
{
    syncSize();
    if (!m_drag_from || event->button() != Qt::LeftButton)
        return;
    m_drag_from.reset();
    unsetCursor();
    if (!m_dragged)
        Q_EMIT clicked(m_view.toGeo(event->position()));
}

void SlippyMapWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    zoomBy(event->button() == Qt::RightButton ? -1 : 1, event->position());
}

void SlippyMapWidget::wheelEvent(QWheelEvent *event)
{
    syncSize();
    // one notch is 120; touchpads send smaller steps
    m_wheel_accum += event->angleDelta().y();
    const int steps = static_cast<int>(m_wheel_accum / 120.0);
    if (steps != 0) {
        m_wheel_accum -= steps * 120.0;
        zoomBy(steps, event->position());
    }
    event->accept();
}

void SlippyMapWidget::keyPressEvent(QKeyEvent *event)
{
    syncSize();
    const QPointF middle(width() / 2.0, height() / 2.0);
    constexpr double kStepPx = 100.0;
    switch (event->key()) {
    case Qt::Key_Plus:
    case Qt::Key_Equal: zoomBy(1, middle); break;
    case Qt::Key_Minus: zoomBy(-1, middle); break;
    case Qt::Key_Left:
        m_view.panBy({kStepPx, 0.0});
        changed();
        break;
    case Qt::Key_Right:
        m_view.panBy({-kStepPx, 0.0});
        changed();
        break;
    case Qt::Key_Up:
        m_view.panBy({0.0, kStepPx});
        changed();
        break;
    case Qt::Key_Down:
        m_view.panBy({0.0, -kStepPx});
        changed();
        break;
    default: QWidget::keyPressEvent(event);
    }
}

void SlippyMapWidget::zoomBy(int steps, const QPointF &anchor)
{
    const int before = m_view.zoom();
    m_view.zoomAt(before + steps, anchor, m_provider.max_zoom);
    if (m_view.zoom() != before)
        changed();
}

} // namespace jetsked::gui
