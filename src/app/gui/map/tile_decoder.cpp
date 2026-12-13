// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/gui/tile_decoder.h"

namespace jetsked::gui {

QImage TileDecoder::decode(const QByteArray &bytes)
{
    QImage img;
    if (!img.loadFromData(bytes) || img.isNull())
        return {};
    // indexed PNGs (OSM) would otherwise be converted on every paint
    return img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

void TileDecoder::decodeTile(quint32 provider, quint64 tile_key, const QByteArray &bytes)
{
    const QImage img = decode(bytes);
    if (!img.isNull())
        Q_EMIT tileDecoded(provider, tile_key, img);
}

} // namespace jetsked::gui
