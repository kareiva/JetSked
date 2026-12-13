// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/maps/tile_cache.h"

#include <QDateTime>
#include <QDir>
#include <QLocale>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimeZone>

#include <array>

namespace jetsked::maps {

namespace {

using Clock = CachedTile::Clock;

const std::array<Migration, 1> &migrations()
{
    // Tiles and TilesData as upstream (GMap.NET); TileMeta is JetSked's.
    // Times in TileMeta are Unix seconds (INTEGER, 64-bit in SQLite).
    static const std::array<Migration, 1> steps{Migration{
        .version = 1,
        .sql = QStringLiteral(
            "CREATE TABLE Tiles (id INTEGER NOT NULL PRIMARY KEY, X INTEGER NOT NULL, Y INTEGER NOT NULL, "
            "Zoom INTEGER NOT NULL, Type UNSIGNED INTEGER NOT NULL, CacheTime DATETIME);"
            "CREATE UNIQUE INDEX IndexOfTiles ON Tiles (X, Y, Zoom, Type);"
            "CREATE TABLE TilesData (id INTEGER NOT NULL PRIMARY KEY CONSTRAINT fk_Tiles_id REFERENCES "
            "Tiles(id) "
            "ON DELETE CASCADE, Tile BLOB NULL);"
            "CREATE TABLE TileMeta (id INTEGER NOT NULL PRIMARY KEY REFERENCES Tiles(id) ON DELETE CASCADE, "
            "ETag BLOB, LastModified BLOB, Fetched INTEGER NOT NULL, Expires INTEGER NOT NULL);"
            "CREATE INDEX IndexOfTileMetaFetched ON TileMeta (Fetched)"),
    }};
    return steps;
}

qint64 seconds(Clock::time_point t)
{
    return std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count();
}

Clock::time_point fromSeconds(qint64 s)
{
    return Clock::time_point{std::chrono::seconds{s}};
}

Result<void> sqlFail(const QSqlQuery &q, const char *what)
{
    return fail(QStringLiteral("tile cache: %1: %2").arg(QLatin1StringView(what), q.lastError().text()));
}

} // namespace

Clock::time_point expiryFrom(const QByteArray &cache_control, const QByteArray &expires,
                             Clock::time_point now)
{
    for (QByteArray part : cache_control.split(',')) {
        part = part.trimmed().toLower();
        if (part == "no-store" || part == "no-cache")
            return now;
        if (part.startsWith("max-age=")) {
            bool ok = false;
            const qint64 s = part.mid(8).toLongLong(&ok);
            if (ok && s >= 0)
                return now + std::chrono::seconds{s};
        }
    }
    if (!expires.isEmpty()) {
        // RFC 7231 date: "Wed, 21 Oct 2015 07:28:00 GMT"
        QString text = QString::fromLatin1(expires.trimmed());
        if (text.endsWith(u"GMT"))
            text = text.left(text.size() - 3) + QStringLiteral("+0000");
        const QDateTime t = QDateTime::fromString(text, Qt::RFC2822Date);
        if (t.isValid())
            return fromSeconds(t.toSecsSinceEpoch());
    }
    return now + kDefaultTileLifetime;
}

QString TileCache::defaultFile(const QString &data_dir)
{
    return QDir(data_dir).filePath(QStringLiteral("maps.db3"));
}

Result<TileCache> TileCache::open(const QString &file)
{
    auto db = Database::open(file, migrations());
    if (!db)
        return std::unexpected(db.error());
    QSqlQuery q(db->handle());
    (void)q.exec(QStringLiteral("PRAGMA foreign_keys = ON"));
    return TileCache(std::move(*db));
}

Result<std::optional<CachedTile>> TileCache::get(ProviderId provider, const TileId &id) const
{
    QSqlQuery q(m_db.handle());
    q.prepare(QStringLiteral("SELECT d.Tile, m.ETag, m.LastModified, m.Fetched, m.Expires FROM Tiles t "
                             "JOIN TilesData d ON d.id = t.id LEFT JOIN TileMeta m ON m.id = t.id "
                             "WHERE t.X = ? AND t.Y = ? AND t.Zoom = ? AND t.Type = ?"));
    q.addBindValue(id.x);
    q.addBindValue(id.y);
    q.addBindValue(id.zoom);
    q.addBindValue(static_cast<quint32>(provider));
    if (!q.exec())
        return std::unexpected(sqlFail(q, "read").error());
    if (!q.next())
        return std::optional<CachedTile>{};
    CachedTile t;
    t.image = q.value(0).toByteArray();
    t.etag = q.value(1).toByteArray();
    t.last_modified = q.value(2).toByteArray();
    t.fetched = fromSeconds(q.value(3).toLongLong());
    // no TileMeta row: an old row, revalidate it
    t.expires = q.value(4).isNull() ? Clock::time_point{} : fromSeconds(q.value(4).toLongLong());
    return std::optional<CachedTile>{std::move(t)};
}

Result<void> TileCache::put(ProviderId provider, const TileId &id, const CachedTile &tile)
{
    QSqlDatabase h = m_db.handle();
    if (!h.transaction())
        return fail(QStringLiteral("tile cache: cannot start a transaction"));
    QSqlQuery q(h);
    q.prepare(QStringLiteral("INSERT INTO Tiles (X, Y, Zoom, Type, CacheTime) VALUES (?, ?, ?, ?, ?) "
                             "ON CONFLICT (X, Y, Zoom, Type) DO UPDATE SET CacheTime = excluded.CacheTime "
                             "RETURNING id"));
    q.addBindValue(id.x);
    q.addBindValue(id.y);
    q.addBindValue(id.zoom);
    q.addBindValue(static_cast<quint32>(provider));
    q.addBindValue(QDateTime::fromSecsSinceEpoch(seconds(tile.fetched), QTimeZone::UTC)
                       .toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    if (!q.exec() || !q.next()) {
        h.rollback();
        return sqlFail(q, "write tile");
    }
    const qint64 row = q.value(0).toLongLong();
    q.finish();
    QSqlQuery d(h);
    d.prepare(QStringLiteral("INSERT OR REPLACE INTO TilesData (id, Tile) VALUES (?, ?)"));
    d.addBindValue(row);
    d.addBindValue(tile.image);
    QSqlQuery m(h);
    m.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO TileMeta (id, ETag, LastModified, Fetched, Expires) VALUES (?, ?, ?, ?, ?)"));
    m.addBindValue(row);
    m.addBindValue(tile.etag);
    m.addBindValue(tile.last_modified);
    m.addBindValue(seconds(tile.fetched));
    m.addBindValue(seconds(tile.expires));
    if (!d.exec() || !m.exec()) {
        h.rollback();
        return sqlFail(d.lastError().isValid() ? d : m, "write tile data");
    }
    if (!h.commit())
        return fail(QStringLiteral("tile cache: commit failed"));
    return {};
}

Result<void> TileCache::revalidated(ProviderId provider, const TileId &id, Clock::time_point expires,
                                    const QByteArray &etag)
{
    QSqlQuery q(m_db.handle());
    q.prepare(
        QStringLiteral("UPDATE TileMeta SET Expires = ?, ETag = COALESCE(NULLIF(?, ''), ETag) "
                       "WHERE id = (SELECT id FROM Tiles WHERE X = ? AND Y = ? AND Zoom = ? AND Type = ?)"));
    q.addBindValue(seconds(expires));
    q.addBindValue(etag);
    q.addBindValue(id.x);
    q.addBindValue(id.y);
    q.addBindValue(id.zoom);
    q.addBindValue(static_cast<quint32>(provider));
    if (!q.exec())
        return sqlFail(q, "update expiry");
    return {};
}

Result<qint64> TileCache::count() const
{
    QSqlQuery q(m_db.handle());
    if (!q.exec(QStringLiteral("SELECT COUNT(*) FROM Tiles")) || !q.next())
        return std::unexpected(sqlFail(q, "count").error());
    return q.value(0).toLongLong();
}

Result<qint64> TileCache::removeFetchedBefore(Clock::time_point t)
{
    QSqlQuery q(m_db.handle());
    q.prepare(QStringLiteral("DELETE FROM Tiles WHERE id IN (SELECT id FROM TileMeta WHERE Fetched < ?)"));
    q.addBindValue(seconds(t));
    if (!q.exec())
        return std::unexpected(sqlFail(q, "prune").error());
    return q.numRowsAffected();
}

} // namespace jetsked::maps
