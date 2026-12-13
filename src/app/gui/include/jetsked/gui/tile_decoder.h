// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// Decodes map tiles (PNG/JPEG) off the GUI thread. It lives in the tile
// thread next to maps::TileFetcher (which may not use Qt Gui): the fetcher's
// bytes come in, ready-to-paint images go out to the map widget. Decoding
// and converting to the paint format were most of the GUI thread's time
// while panning.

#include <QImage>
#include <QObject>

namespace jetsked::gui {

class TileDecoder : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    /// Decode \p bytes into the premultiplied ARGB32 format QPainter draws
    /// fastest; a null image if the data is not an image.
    [[nodiscard]] static QImage decode(const QByteArray &bytes);

    // a slot, connected from the fetcher's tileReady
    void decodeTile(quint32 provider, quint64 tile_key, const QByteArray &bytes);

Q_SIGNALS:
    void tileDecoded(quint32 provider, quint64 tile_key, const QImage &image);
};

} // namespace jetsked::gui
