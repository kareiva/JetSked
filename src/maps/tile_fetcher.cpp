// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/maps/tile_fetcher.h"

#include "jetsked/maps/logging.h"

#include <QDateTime>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace jetsked::maps {

namespace {

using Clock = CachedTile::Clock;

/// Seconds from a Retry-After value (delta-seconds or an HTTP date).
std::optional<std::chrono::seconds> retryAfter(const QByteArray &v, Clock::time_point now)
{
    bool ok = false;
    const qint64 s = v.trimmed().toLongLong(&ok);
    if (ok && s >= 0)
        return std::chrono::seconds{s};
    QString text = QString::fromLatin1(v.trimmed());
    if (text.endsWith(u"GMT"))
        text = text.left(text.size() - 3) + QStringLiteral("+0000");
    const QDateTime t = QDateTime::fromString(text, Qt::RFC2822Date);
    if (!t.isValid())
        return std::nullopt;
    const auto when = Clock::time_point{std::chrono::seconds{t.toSecsSinceEpoch()}};
    return std::chrono::duration_cast<std::chrono::seconds>(std::max(when - now, Clock::duration::zero()));
}

} // namespace

TileFetcher::TileFetcher(Config config, QObject *parent)
    : QObject(parent), m_config(std::move(config)), m_net(std::make_unique<QNetworkAccessManager>()),
      m_resume(new QTimer(this))
{
    m_config.max_parallel = std::max(1, m_config.max_parallel);
    m_resume->setSingleShot(true);
    connect(m_resume, &QTimer::timeout, this, &TileFetcher::pump);
    // same-origin redirects only; tiles never need cross-site ones
    m_net->setRedirectPolicy(QNetworkRequest::SameOriginRedirectPolicy);
}

TileFetcher::~TileFetcher()
{
    for (QNetworkReply *r : std::as_const(m_in_flight)) {
        r->disconnect(this);
        r->abort();
        r->deleteLater();
    }
}

int TileFetcher::inFlight() const noexcept
{
    return static_cast<int>(m_in_flight.size());
}

qsizetype TileFetcher::queued() const noexcept
{
    return static_cast<qsizetype>(m_queue.size());
}

void TileFetcher::ensureCache()
{
    if (m_cache_opened)
        return;
    m_cache_opened = true;
    if (m_config.cache_file.isEmpty())
        return;
    if (auto c = TileCache::open(m_config.cache_file))
        m_cache = std::move(*c);
    else
        qCWarning(jetsked_maps).noquote() << "tile cache unavailable:" << c.error().message;
}

void TileFetcher::setProvider(const TileProvider &provider, const QString &api_key)
{
    for (QNetworkReply *r : std::as_const(m_in_flight)) {
        r->disconnect(this);
        r->abort();
        r->deleteLater();
    }
    m_in_flight.clear();
    m_queue.clear();
    m_wanted.clear();
    m_failed.clear();
    m_provider = provider;
    m_api_key = api_key;
}

void TileFetcher::request(const QList<quint64> &tile_keys)
{
    if (!m_provider)
        return;
    const TileProvider &prov = *m_provider;
    ensureCache();
    const auto now = Clock::now();
    const auto provider = static_cast<quint32>(prov.id);
    m_wanted = QSet<quint64>(tile_keys.cbegin(), tile_keys.cend());
    // drop queued tiles the map no longer shows (in-flight ones finish)
    std::erase_if(m_queue, [this](quint64 k) { return !m_wanted.contains(k); });
    for (const quint64 key : tile_keys) {
        const TileId id = TileId::fromKey(key);
        if (!id.isValid() || id.zoom > prov.max_zoom || m_failed.contains(key) || m_in_flight.contains(key) ||
            std::ranges::find(m_queue, key) != m_queue.end())
            continue;
        if (m_cache) {
            if (auto t = m_cache->get(prov.id, id); t && *t) {
                Q_EMIT tileReady(provider, key, (*t)->image);
                if ((*t)->isFresh(now))
                    continue;
            }
        }
        m_queue.push_back(key);
    }
    pump();
}

void TileFetcher::pump()
{
    if (!m_provider)
        return;
    const TileProvider &prov = *m_provider;
    const auto now = Clock::now();
    if (now < m_paused_until) {
        m_resume->start(static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(m_paused_until - now).count() + 1));
        return;
    }
    while (!m_queue.empty() && m_in_flight.size() < m_config.max_parallel) {
        const quint64 key = m_queue.front();
        m_queue.pop_front();
        start(prov, key);
    }
}

void TileFetcher::start(const TileProvider &prov, quint64 key)
{
    const TileId id = TileId::fromKey(key);
    QNetworkRequest req(QUrl(tileUrl(prov, id.zoom, id.x, id.y, m_api_key)));
    req.setHeader(QNetworkRequest::UserAgentHeader, tileUserAgent());
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    req.setTransferTimeout(30'000);
    if (m_cache) {
        if (auto t = m_cache->get(prov.id, id); t && *t) {
            if (!(*t)->etag.isEmpty())
                req.setRawHeader("If-None-Match", (*t)->etag);
            if (!(*t)->last_modified.isEmpty())
                req.setRawHeader("If-Modified-Since", (*t)->last_modified);
        }
    }
    QNetworkReply *reply = m_net->get(req);
    m_in_flight.insert(key, reply);
    const auto provider = static_cast<quint32>(prov.id);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, key, provider] { finished(reply, key, provider); });
}

void TileFetcher::finished(QNetworkReply *reply, quint64 key, quint32 provider)
{
    reply->deleteLater();
    m_in_flight.remove(key);
    if (!m_provider || static_cast<quint32>(m_provider->id) != provider) {
        pump();
        return;
    }
    const TileProvider &prov = *m_provider;
    const auto now = Clock::now();
    const TileId id = TileId::fromKey(key);
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray cache_control = reply->rawHeader("Cache-Control");
    const QByteArray expires = reply->rawHeader("Expires");

    if (status == 200) {
        const CachedTile t{.image = reply->readAll(),
                           .etag = reply->rawHeader("ETag"),
                           .last_modified = reply->rawHeader("Last-Modified"),
                           .fetched = now,
                           .expires = expiryFrom(cache_control, expires, now)};
        if (m_cache)
            if (auto r = m_cache->put(prov.id, id, t); !r)
                qCWarning(jetsked_maps).noquote() << r.error().message;
        Q_EMIT tileReady(provider, key, t.image);
    } else if (status == 304) {
        if (m_cache)
            if (auto r = m_cache->revalidated(prov.id, id, expiryFrom(cache_control, expires, now),
                                              reply->rawHeader("ETag"));
                !r)
                qCWarning(jetsked_maps).noquote() << r.error().message;
    } else if (status == 429 || status == 503 || status == 0) {
        const auto wait = retryAfter(reply->rawHeader("Retry-After"), now).value_or(m_config.backoff);
        m_paused_until = now + wait;
        qCWarning(jetsked_maps).noquote()
            << prov.name << "asks to slow down; pausing tile requests for" << wait.count() << "s";
        if (m_wanted.contains(key))
            m_queue.push_front(key); // try again after the pause
        Q_EMIT tileFailed(provider, key, status);
    } else {
        // 4xx (and other errors): don't hammer the server with it again
        m_failed.insert(key);
        qCDebug(jetsked_maps) << "tile" << id.zoom << id.x << id.y << "failed with HTTP" << status;
        Q_EMIT tileFailed(provider, key, status);
    }
    pump();
}

} // namespace jetsked::maps
