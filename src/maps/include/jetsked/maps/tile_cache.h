// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// The map tile cache, maps.db3. Port of ScoutBase.Maps/MapDatabase.cs: the
// GMap.NET Tiles/TilesData schema, plus a TileMeta side table with the HTTP
// validators (ETag, Last-Modified) and the expiry, so tiles are revalidated
// with conditional requests as the OSM tile policy asks
// (docs/map-providers.md). Existing upstream caches are not imported (D10).
//
// One connection per thread: open the cache in the thread that uses it.

#include "jetsked/core/database.h"
#include "jetsked/core/result.h"
#include "jetsked/maps/provider.h"
#include "jetsked/maps/tile.h"

#include <QByteArray>
#include <QString>

#include <chrono>
#include <optional>

namespace jetsked::maps {

/// When no Cache-Control/Expires header can be read (docs/map-providers.md).
inline constexpr std::chrono::days kDefaultTileLifetime{7};

struct CachedTile {
    using Clock = std::chrono::system_clock;
    QByteArray image; ///< PNG or JPEG bytes as received
    QByteArray etag;
    QByteArray last_modified;
    Clock::time_point fetched;
    Clock::time_point expires;
    [[nodiscard]] bool isFresh(Clock::time_point now) const noexcept { return now < expires; }
};

/// The expiry from a response's Cache-Control (max-age) or Expires header;
/// \p now + kDefaultTileLifetime when neither can be read. "no-store" and
/// "no-cache" count as already expired (revalidate on next use).
[[nodiscard]] CachedTile::Clock::time_point
expiryFrom(const QByteArray &cache_control, const QByteArray &expires, CachedTile::Clock::time_point now);

class TileCache {
public:
    using Clock = CachedTile::Clock;

    /// maps.db3 in \p data_dir.
    [[nodiscard]] static QString defaultFile(const QString &data_dir);
    [[nodiscard]] static Result<TileCache> open(const QString &file);

    [[nodiscard]] Result<std::optional<CachedTile>> get(ProviderId provider, const TileId &id) const;
    /// Insert or replace a tile and its validators.
    [[nodiscard]] Result<void> put(ProviderId provider, const TileId &id, const CachedTile &tile);
    /// After a 304: keep the image, update the expiry (and the ETag if sent).
    [[nodiscard]] Result<void> revalidated(ProviderId provider, const TileId &id, Clock::time_point expires,
                                           const QByteArray &etag = {});
    [[nodiscard]] Result<qint64> count() const;
    /// Drop tiles fetched before \p t. Returns how many.
    [[nodiscard]] Result<qint64> removeFetchedBefore(Clock::time_point t);

private:
    explicit TileCache(Database db) : m_db(std::move(db)) {}
    Database m_db;
};

} // namespace jetsked::maps
