// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/maps/provider.h"
#include "jetsked/maps/tile.h"
#include "jetsked/maps/tile_cache.h"
#include "jetsked/maps/tile_fetcher.h"
#include "jetsked/maps/viewport.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QTemporaryDir>

#include <vector>

#include "mock_http_server.h"

using namespace jetsked;
using namespace jetsked::maps;
using Catch::Approx;
using std::chrono::seconds;

namespace {

constexpr CachedTile::Clock::time_point kT0{seconds{1'800'000'000}};

/// Spin the event loop until \p done or 5 s.
template <typename F> bool waitFor(F done)
{
    const QDeadlineTimer deadline(5'000);
    while (!done() && !deadline.hasExpired())
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    return done();
}

struct Received {
    std::vector<std::pair<quint64, QByteArray>> ready;
    std::vector<std::pair<quint64, int>> failed;
};

void collect(const TileFetcher &f, Received &r)
{
    QObject::connect(&f, &TileFetcher::tileReady,
                     [&r](quint32, quint64 k, const QByteArray &img) { r.ready.emplace_back(k, img); });
    QObject::connect(&f, &TileFetcher::tileFailed,
                     [&r](quint32, quint64 k, int status) { r.failed.emplace_back(k, status); });
}

TileProvider mockProvider(const test::MockHttpServer &server)
{
    return customProvider(server.url().toString() + QStringLiteral("{z}/{x}/{y}.png"), QStringLiteral("test"))
        .value();
}

} // namespace

TEST_CASE("Web Mercator tile maths", "[maps]")
{
    // zoom 0: the whole world in one 256 px tile
    const QPointF c = toWorldPx({.lat_deg = 0.0, .lon_deg = 0.0}, 0);
    CHECK(c.x() == Approx(128.0));
    CHECK(c.y() == Approx(128.0));
    // Vilnius at zoom 10 (OSM tile 583/325)
    const QPointF v = toWorldPx({.lat_deg = 54.6872, .lon_deg = 25.2797}, 10);
    CHECK(static_cast<int>(v.x()) / kTileSize == 583);
    CHECK(static_cast<int>(v.y()) / kTileSize == 325);
    const auto back = fromWorldPx(v, 10);
    CHECK(back.lat_deg == Approx(54.6872).margin(1e-9));
    CHECK(back.lon_deg == Approx(25.2797).margin(1e-9));
    CHECK(fromWorldPx({-10.0, 0.0}, 0).lon_deg == Approx(180.0 - 10.0 / 256.0 * 360.0)); // wraps
    CHECK(toWorldPx({.lat_deg = 89.0, .lon_deg = 0.0}, 0).y() == Approx(0.0).margin(1e-6));

    const TileId t{.zoom = 12, .x = 2345, .y = 1234};
    CHECK(TileId::fromKey(t.key()) == t);
    CHECK(t.parent() == TileId{.zoom = 11, .x = 1172, .y = 617});
    CHECK_FALSE((TileId{.zoom = 1, .x = 2, .y = 0}).isValid());
}

TEST_CASE("the tiles for a view, nearest first, with a margin", "[maps]")
{
    // a 600×400 px view centred inside zoom 5
    const QRectF view(1000.0, 1000.0, 600.0, 400.0);
    const auto tiles = tilesFor(view, 5, 1);
    // columns 3..6 → 2..7 with margin, rows 3..5 → 2..6
    CHECK(tiles.size() == 30);                                 // 6 × 5
    CHECK(tiles.front() == TileId{.zoom = 5, .x = 5, .y = 4}); // under the centre (1300, 1200)
    // wraps around the antimeridian; no duplicates for a view wider than the world
    const auto world = tilesFor(QRectF(-300.0, 0.0, 1200.0, 256.0), 1, 1);
    CHECK(world.size() == 4);
    CHECK(tilesFor(QRectF(0, 0, 10, 10), 25).isEmpty());
}

TEST_CASE("providers follow the policy", "[maps]")
{
    const auto &all = builtinProviders();
    REQUIRE_FALSE(all.empty());
    CHECK(all.front().key == u"osm"); // the default
    for (const auto &p : all) {
        CHECK(p.url_template.startsWith(u"https://"));
        CHECK_FALSE(p.attribution.isEmpty());
        CHECK(p.viewport_only);
    }
    CHECK(tileUrl(*providerByKey(QStringLiteral("osm")), 3, 4, 2) ==
          u"https://tile.openstreetmap.org/3/4/2.png");
    CHECK(tileUrl(*providerByKey(QStringLiteral("opentopomap")), 3, 4, 2)
              .startsWith(u"https://a.tile.")); // (4 + 2) % 3
    const auto tf = providerByKey(QStringLiteral("thunderforest-outdoors"));
    REQUIRE(tf);
    CHECK(tf->needs_api_key);
    CHECK(tileUrl(*tf, 1, 0, 0, QStringLiteral("k&y")).endsWith(u"apikey=k%26y"));
    CHECK(tileUserAgent().startsWith("JetSked/"));
    CHECK_FALSE(tileUserAgent().contains("Mozilla"));
    CHECK_FALSE(customProvider(QStringLiteral("https://example.org/{z}/{x}.png"), {}));
    CHECK_FALSE(customProvider(QStringLiteral("ftp://example.org/{z}/{x}/{y}.png"), {}));
    CHECK(customProvider(QStringLiteral("http://tiles.local/{z}/{x}/{y}.png"), QStringLiteral("me")));
}

TEST_CASE("tile expiry from the response headers", "[maps]")
{
    CHECK(expiryFrom("max-age=3600, public", {}, kT0) == kT0 + seconds{3600});
    CHECK(expiryFrom("no-cache", {}, kT0) == kT0);
    CHECK(expiryFrom({}, "Wed, 21 Oct 2015 07:28:00 GMT", kT0) ==
          CachedTile::Clock::time_point{seconds{1'445'412'480}});
    CHECK(expiryFrom({}, {}, kT0) == kT0 + kDefaultTileLifetime); // 7 days
    CHECK(expiryFrom("max-age=abc", "garbage", kT0) == kT0 + kDefaultTileLifetime);
}

TEST_CASE("the tile cache keeps tiles and validators", "[maps]")
{
    const QTemporaryDir dir;
    auto cache = TileCache::open(TileCache::defaultFile(dir.path()));
    REQUIRE(cache);
    const TileId id{.zoom = 3, .x = 4, .y = 2};
    CHECK_FALSE(cache->get(ProviderId::Osm, id).value());
    const CachedTile t{.image = "PNG1",
                       .etag = "\"abc\"",
                       .last_modified = "Wed, 21 Oct 2015 07:28:00 GMT",
                       .fetched = kT0,
                       .expires = kT0 + seconds{60}};
    REQUIRE(cache->put(ProviderId::Osm, id, t));
    auto got = cache->get(ProviderId::Osm, id).value();
    REQUIRE(got);
    CHECK(got->image == "PNG1");
    CHECK(got->etag == "\"abc\"");
    CHECK(got->isFresh(kT0 + seconds{59}));
    CHECK_FALSE(got->isFresh(kT0 + seconds{60}));
    CHECK_FALSE(cache->get(ProviderId::OpenTopoMap, id).value()); // per provider

    REQUIRE(cache->revalidated(ProviderId::Osm, id, kT0 + seconds{3600}));
    got = cache->get(ProviderId::Osm, id).value();
    CHECK(got->expires == kT0 + seconds{3600});
    CHECK(got->etag == "\"abc\"");

    CachedTile newer = t;
    newer.image = "PNG2";
    newer.fetched = kT0 + seconds{10};
    REQUIRE(cache->put(ProviderId::Osm, id, newer));
    CHECK(cache->count().value() == 1);
    CHECK(cache->get(ProviderId::Osm, id).value()->image == "PNG2");
    CHECK(cache->removeFetchedBefore(kT0 + seconds{11}).value() == 1);
    CHECK(cache->count().value() == 0);
}

TEST_CASE("the fetcher asks politely and only for wanted tiles", "[maps]")
{
    test::MockHttpServer server;
    REQUIRE(server.isListening());
    server.set("/3/4/2.png", test::MockHttpServer::Response{
                                 200, "PNG-A", {{"ETag", "\"v1\""}, {"Cache-Control", "max-age=0"}}});
    server.set("/3/5/2.png", "PNG-B");
    const QTemporaryDir dir;
    TileFetcher f(
        {.cache_file = TileCache::defaultFile(dir.path()), .max_parallel = 1, .backoff = seconds{60}});
    Received r;
    collect(f, r);
    f.setProvider(mockProvider(server));
    const quint64 a = TileId{.zoom = 3, .x = 4, .y = 2}.key();
    const quint64 b = TileId{.zoom = 3, .x = 5, .y = 2}.key();
    f.request({a, b});
    REQUIRE(waitFor([&] { return r.ready.size() == 2; }));
    CHECK(r.ready[0] == std::pair<quint64, QByteArray>{a, "PNG-A"});
    REQUIRE(server.requests().size() == 2);
    for (const auto &req : server.requests()) {
        CHECK(req.headers.value("user-agent").startsWith("JetSked/"));
        CHECK_FALSE(req.headers.contains("referer"));
    }

    // A is stale (max-age=0): served from the cache, then revalidated with its ETag
    server.clearRequests();
    r.ready.clear();
    server.set("/3/4/2.png", test::MockHttpServer::Response{304, {}, {{"Cache-Control", "max-age=3600"}}});
    f.request({a});
    REQUIRE(waitFor([&] { return server.requests().size() == 1 && f.inFlight() == 0; }));
    CHECK(server.requests()[0].headers.value("if-none-match") == "\"v1\"");
    REQUIRE(r.ready.size() == 1);
    CHECK(r.ready[0].second == "PNG-A");
    // now fresh for an hour: no request at all
    server.clearRequests();
    f.request({a});
    QCoreApplication::processEvents();
    CHECK(server.requests().isEmpty());

    // unwanted queued tiles are dropped: ask for many, then for one
    server.clearRequests();
    QList<quint64> many;
    for (int x = 0; x < 8; ++x)
        many.push_back(TileId{.zoom = 3, .x = x, .y = 5}.key());
    f.request(many);
    f.request({TileId{.zoom = 3, .x = 0, .y = 5}.key()});
    REQUIRE(waitFor([&] { return f.inFlight() == 0; }));
    CHECK(server.requests().size() <= 2); // the one in flight plus the wanted one
}

TEST_CASE("the fetcher pauses after 429 and does not retry 404", "[maps]")
{
    test::MockHttpServer server;
    server.set("/2/1/1.png", test::MockHttpServer::Response{429, "slow down", {{"Retry-After", "120"}}});
    TileFetcher f({.cache_file = {}, .max_parallel = 2, .backoff = seconds{60}});
    Received r;
    collect(f, r);
    f.setProvider(mockProvider(server));
    const quint64 limited = TileId{.zoom = 2, .x = 1, .y = 1}.key();
    const quint64 missing = TileId{.zoom = 2, .x = 0, .y = 0}.key();
    f.request({limited});
    REQUIRE(waitFor([&] { return !r.failed.empty(); }));
    CHECK(r.failed[0] == std::pair<quint64, int>{limited, 429});
    // paused: a new request goes nowhere
    server.clearRequests();
    f.request({limited, missing});
    QCoreApplication::processEvents();
    CHECK(server.requests().isEmpty());
    CHECK(f.queued() == 2);

    TileFetcher g({.cache_file = {}, .max_parallel = 2, .backoff = seconds{60}});
    Received s;
    collect(g, s);
    g.setProvider(mockProvider(server));
    g.request({missing});
    REQUIRE(waitFor([&] { return !s.failed.empty(); }));
    CHECK(s.failed[0].second == 404);
    server.clearRequests();
    g.request({missing});
    QCoreApplication::processEvents();
    CHECK(server.requests().isEmpty());
}

TEST_CASE("the viewport maps positions to the screen and back", "[maps]")
{
    Viewport v({.lat_deg = 54.6872, .lon_deg = 25.2797}, 10, {800.0, 600.0});
    CHECK(v.toScreen(v.center()).x() == Approx(400.0));
    CHECK(v.toScreen(v.center()).y() == Approx(300.0));
    const auto g = v.toGeo({100.0, 50.0});
    CHECK(v.toScreen(g).x() == Approx(100.0));
    CHECK(v.toScreen(g).y() == Approx(50.0));

    // dragging right by 10 px moves the centre west
    const double lon = v.center().lon_deg;
    v.panBy({10.0, 0.0});
    CHECK(v.center().lon_deg < lon);

    // zooming keeps the point under the mouse in place
    const QPointF anchor{200.0, 150.0};
    const auto under = v.toGeo(anchor);
    v.zoomAt(12, anchor);
    CHECK(v.zoom() == 12);
    CHECK(v.toScreen(under).x() == Approx(anchor.x()).margin(1e-6));
    CHECK(v.toScreen(under).y() == Approx(anchor.y()).margin(1e-6));
    v.zoomAt(30, anchor, 17);
    CHECK(v.zoom() == 17);

    // across the antimeridian a point east of 180° is drawn to the right
    const Viewport pacific({.lat_deg = 0.0, .lon_deg = 179.0}, 4, {800.0, 600.0});
    CHECK(pacific.toScreen({.lat_deg = 0.0, .lon_deg = -179.0}).x() > 400.0);

    // the fetch list covers the screen plus one tile around it
    const Viewport small({.lat_deg = 0.0, .lon_deg = 0.0}, 3, {256.0, 256.0});
    CHECK(small.wantedTiles(1).size() == 16);
    CHECK(small.metresPerPixel() == Approx(40'075'016.686 / 2048.0));
}
