// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/gui/map_layers.h"
#include "jetsked/gui/slippy_map.h"
#include "jetsked/gui/tile_decoder.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QBuffer>
#include <QDeadlineTimer>
#include <QImage>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

using namespace jetsked;
using namespace jetsked::gui;
using Catch::Approx;

namespace {

QByteArray png(QColor c)
{
    QImage img(256, 256, QImage::Format_RGB32);
    img.fill(c);
    QByteArray out;
    QBuffer b(&out);
    b.open(QIODevice::WriteOnly);
    img.save(&b, "PNG");
    return out;
}

template <typename F> bool waitFor(F done)
{
    const QDeadlineTimer deadline(3'000);
    while (!done() && !deadline.hasExpired())
        QApplication::processEvents(QEventLoop::AllEvents, 10);
    return done();
}

void mouse(QWidget &w, QEvent::Type type, QPointF at, Qt::MouseButton button = Qt::LeftButton)
{
    const Qt::MouseButtons held =
        type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MouseButtons(button);
    QMouseEvent e(type, at, w.mapToGlobal(at), button, held, Qt::NoModifier);
    QApplication::sendEvent(&w, &e);
}

} // namespace

TEST_CASE("the map asks for the tiles it shows", "[gui][map]")
{
    SlippyMapWidget map;
    map.resize(512, 512);
    QList<quint64> wanted;
    QObject::connect(&map, &SlippyMapWidget::tilesWanted, [&wanted](const QList<quint64> &k) { wanted = k; });
    map.setCenter({.lat_deg = 54.6872, .lon_deg = 25.2797});
    map.setZoom(10);
    REQUIRE(waitFor([&] { return !wanted.isEmpty(); }));
    // 512 px = 2–3 tiles per axis plus one around: at most 5×5
    CHECK(wanted.size() <= 25);
    CHECK(maps::TileId::fromKey(wanted.front()).zoom == 10);
    CHECK(map.provider().key == u"osm"); // the default
}

TEST_CASE("tiles from the fetcher are shown, others ignored", "[gui][map]")
{
    SlippyMapWidget map;
    map.resize(256, 256);
    map.setCenter({.lat_deg = 0.0, .lon_deg = 0.0});
    map.setZoom(1);
    const auto osm = static_cast<quint32>(maps::ProviderId::Osm);
    const quint64 key = maps::TileId{.zoom = 1, .x = 0, .y = 0}.key();
    map.setTile(osm, key, png(Qt::red));
    CHECK(map.cachedTiles() == 1);
    map.setTile(static_cast<quint32>(maps::ProviderId::OpenTopoMap), key, png(Qt::blue)); // other provider
    map.setTile(osm, maps::TileId{.zoom = 1, .x = 1, .y = 0}.key(), "not an image");
    CHECK(map.cachedTiles() == 1);
    // the red tile covers the top-left quarter of the view (centre is 0/0)
    const QImage shot = map.grab().toImage();
    CHECK(QColor(shot.pixel(20, 20)) == QColor(Qt::red));
    // switching provider drops the tiles
    map.setProvider(*maps::providerByKey(QStringLiteral("opentopomap")));
    CHECK(map.cachedTiles() == 0);
}

TEST_CASE("the attribution is always drawn bottom-right", "[gui][map]")
{
    SlippyMapWidget map;
    map.resize(400, 300);
    const QRect r = map.attributionRect();
    CHECK(r.right() == 399);
    CHECK(r.bottom() == 299);
    // the text's width depends on the fonts installed (CI containers may
    // have none), the padding does not
    CHECK(r.width() >= 12);
    CHECK(r.height() >= 6);
    // a layer that paints the whole view cannot cover it: it is drawn last
    struct Fill : MapLayer {
        void paint(QPainter &p, const maps::Viewport &v) const override
        {
            p.fillRect(QRectF(QPointF(0, 0), v.size()), Qt::black);
        }
    };
    map.addLayer(std::make_shared<Fill>());
    const QImage shot = map.grab().toImage();
    // sample the box's padding, not its centre: the text is drawn there,
    // and without fonts (CI containers) Qt draws glyphs as solid boxes
    INFO("attribution box " << r.x() << ',' << r.y() << ' ' << r.width() << 'x' << r.height());
    CHECK(QColor(shot.pixel(r.topLeft() + QPoint(2, 1))).lightness() > 128);
}

TEST_CASE("drag pans, a click reports the position, the wheel zooms", "[gui][map]")
{
    SlippyMapWidget map;
    map.resize(400, 400);
    map.setCenter({.lat_deg = 50.0, .lon_deg = 10.0});
    map.setZoom(6);
    const double lon = map.viewport().center().lon_deg;
    mouse(map, QEvent::MouseButtonPress, {200, 200});
    mouse(map, QEvent::MouseMove, {250, 200});
    mouse(map, QEvent::MouseButtonRelease, {250, 200});
    CHECK(map.viewport().center().lon_deg < lon); // dragged right → moved west

    std::optional<geo::GeoPoint> clicked;
    QObject::connect(&map, &SlippyMapWidget::clicked, [&clicked](const geo::GeoPoint &g) { clicked = g; });
    mouse(map, QEvent::MouseButtonPress, {200, 200});
    mouse(map, QEvent::MouseButtonRelease, {200, 200});
    REQUIRE(clicked);
    CHECK(clicked->lat_deg == Approx(map.viewport().center().lat_deg).margin(1e-6));

    QWheelEvent wheel({200, 200}, map.mapToGlobal(QPointF(200, 200)), {}, {0, 120}, Qt::NoButton,
                      Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&map, &wheel);
    CHECK(map.viewport().zoom() == 7);
    // never beyond the provider's limit
    map.setProvider(*maps::providerByKey(QStringLiteral("opentopomap")));
    map.setZoom(25);
    CHECK(map.viewport().zoom() == 17);
}

TEST_CASE("overlay layers", "[gui][map]")
{
    CHECK(LocatorGridLayer::pairsForZoom(3) == 1);
    CHECK(LocatorGridLayer::pairsForZoom(7) == 2);
    CHECK(LocatorGridLayer::pairsForZoom(12) == 3);
    const geo::GeoPoint a{.lat_deg = 54.68, .lon_deg = 25.28};
    const geo::GeoPoint b{.lat_deg = 52.52, .lon_deg = 13.40};
    const auto pts = greatCirclePoints(a, b, 20.0);
    CHECK(pts.size() > 40);
    CHECK(pts.front().lat_deg == a.lat_deg);
    CHECK(pts.back().lon_deg == b.lon_deg);

    // every layer paints without trouble, also across the antimeridian
    QImage img(600, 400, QImage::Format_ARGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    for (const auto &view : {maps::Viewport(a, 3, {600, 400}), maps::Viewport(a, 8, {600, 400}),
                             maps::Viewport({.lat_deg = 0.0, .lon_deg = 179.5}, 12, {600, 400})}) {
        LocatorGridLayer().paint(p, view);
        PathLayer paths;
        paths.setPaths(
            {{.from = a, .to = b, .color = Qt::red, .width_px = 2.0, .label = QStringLiteral("XX2BB")},
             {.from = {.lat_deg = 0.0, .lon_deg = 179.0},
              .to = {.lat_deg = 0.0, .lon_deg = -179.0},
              .color = Qt::blue,
              .width_px = 2.0,
              .label = {}}});
        paths.paint(p, view);
        PlaneLayer planes;
        planes.setPlanes({{.position = a,
                           .heading_deg = 270.0,
                           .label = QStringLiteral("XXA101"),
                           .color = PlaneLayer::altitudeColor(10000.0),
                           .halo = Qt::magenta}});
        planes.paint(p, view);
    }
    p.end();
    CHECK_FALSE(img.isNull());
}

TEST_CASE("plane symbols: altitude colours and an airliner shape", "[gui][map]")
{
    // orange near the ground, green around 11 000 ft, violet at cruise level
    CHECK(PlaneLayer::altitudeColor(0.0).hslHue() == 20);
    CHECK(PlaneLayer::altitudeColor(11'000.0 * 0.3048).hslHue() == 140);
    CHECK(PlaneLayer::altitudeColor(12'500.0).hslHue() == 300);
    CHECK(PlaneLayer::altitudeColor(-50.0) == PlaneLayer::altitudeColor(0.0));
    const auto mid = PlaneLayer::altitudeColor(5'000.0 * 0.3048).hslHue();
    CHECK(mid > 43);
    CHECK(mid < 54);

    // nose up, symmetric, about the requested length
    const QRectF r = PlaneLayer::silhouette(24.0).boundingRect();
    CHECK(r.height() == Approx(24.0));
    CHECK(r.left() == Approx(-r.right()));
    CHECK(r.top() == Approx(-12.0));

    // drawn rotated: a plane heading east has its nose right of the centre
    QImage img(80, 80, QImage::Format_ARGB32);
    img.fill(Qt::white);
    PlaneLayer layer;
    const maps::Viewport view({.lat_deg = 0.0, .lon_deg = 0.0}, 10, {80, 80});
    layer.setPlanes({{.position = {.lat_deg = 0.0, .lon_deg = 0.0},
                      .heading_deg = 90.0,
                      .label = {},
                      .color = Qt::red,
                      .halo = {}}});
    QPainter p(&img);
    layer.paint(p, view);
    p.end();
    CHECK(QColor(img.pixel(49, 40)) != QColor(Qt::white)); // nose, east
    CHECK(QColor(img.pixel(40, 28)) == QColor(Qt::white)); // nothing north
}

TEST_CASE("tiles are decoded once into the paint format", "[gui][map]")
{
    // an indexed (palette) PNG, like OSM serves
    QImage src(8, 8, QImage::Format_Indexed8);
    src.setColorTable({qRgb(10, 20, 30), qRgb(200, 210, 220)});
    src.fill(1);
    QByteArray png;
    QBuffer buf(&png);
    REQUIRE(buf.open(QIODevice::WriteOnly));
    REQUIRE(src.save(&buf, "PNG"));

    const QImage img = TileDecoder::decode(png);
    REQUIRE_FALSE(img.isNull());
    CHECK(img.format() == QImage::Format_ARGB32_Premultiplied);
    CHECK(img.pixel(3, 3) == qRgb(200, 210, 220));
    CHECK(TileDecoder::decode("not an image").isNull());

    TileDecoder decoder;
    int got = 0;
    QObject::connect(&decoder, &TileDecoder::tileDecoded,
                     [&](quint32, quint64 key, const QImage &i) { got += key == 42 && !i.isNull() ? 1 : 0; });
    decoder.decodeTile(1, 42, png);
    decoder.decodeTile(1, 43, "broken"); // nothing emitted
    CHECK(got == 1);
}
