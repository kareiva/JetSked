// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// Fetches map tiles for the visible area, following the tile usage policies
// (docs/map-providers.md): only the tiles the map asks for (viewport plus a
// small margin, never an area download), at most two requests at a time, the
// JetSked User-Agent and no Referer, conditional requests for cached tiles,
// and a pause after 429/503 (Retry-After honoured).
//
// Threading: lives in a worker thread with its own TileCache connection.
// The map widget talks to it only through queued signals and slots.

#include "jetsked/maps/provider.h"
#include "jetsked/maps/tile.h"
#include "jetsked/maps/tile_cache.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

#include <chrono>
#include <deque>
#include <memory>
#include <optional>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace jetsked::maps {

class TileFetcher : public QObject {
    Q_OBJECT
public:
    struct Config {
        /// maps.db3; empty: memory only (nothing kept between runs).
        QString cache_file;
        int max_parallel = 2;
        /// Pause after an error without Retry-After.
        std::chrono::seconds backoff{60};
    };

    explicit TileFetcher(Config config, QObject *parent = nullptr);
    ~TileFetcher() override;
    TileFetcher(const TileFetcher &) = delete;
    TileFetcher &operator=(const TileFetcher &) = delete;

    /// Requests made but not answered yet (for tests and the status bar).
    [[nodiscard]] int inFlight() const noexcept;
    [[nodiscard]] qsizetype queued() const noexcept;

    // slots (connected with function pointers, also across threads)
    /// Switch provider. \p api_key comes from the keyring (never logged).
    /// Drops the queue; answers for the old provider are discarded.
    void setProvider(const jetsked::maps::TileProvider &provider, const QString &api_key = {});
    /// The tiles the map needs now (TileId::key()), most important first.
    /// Replaces the previous wish list: queued tiles that are no longer
    /// wanted are dropped. Cached fresh tiles are answered at once; stale ones
    /// are answered from the cache and revalidated.
    void request(const QList<quint64> &tile_keys);

Q_SIGNALS:
    /// Image bytes (PNG/JPEG) for a tile of \p provider.
    void tileReady(quint32 provider, quint64 tile_key, const QByteArray &image);
    /// A tile could not be fetched (HTTP status or 0 for network errors).
    void tileFailed(quint32 provider, quint64 tile_key, int http_status);

private:
    void ensureCache();
    void pump();
    void start(const TileProvider &provider, quint64 key);
    void finished(QNetworkReply *reply, quint64 key, quint32 provider);

    Config m_config;
    std::optional<TileProvider> m_provider;
    QString m_api_key;
    QNetworkAccessManager *m_net = nullptr; ///< child: moves with the fetcher to its thread
    bool m_cache_opened = false;
    std::optional<TileCache> m_cache;
    std::deque<quint64> m_queue;
    QSet<quint64> m_wanted;
    QHash<quint64, QNetworkReply *> m_in_flight;
    QSet<quint64> m_failed; ///< 4xx: not retried until the provider changes
    CachedTile::Clock::time_point m_paused_until;
    QTimer *m_resume = nullptr;
};

} // namespace jetsked::maps
