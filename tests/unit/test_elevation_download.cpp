// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/elevation/downloader.h"
#include "jetsked/elevation/tile_store.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <cmath>
#include <filesystem>
#include <map>
#include <numbers>
#include <stop_token>

#include "mock_http_server.h"

using namespace jetsked::elevation;
using jetsked::test::MockHttpServer;

namespace {

QByteArray makeTile(int south, int west, std::int16_t value)
{
    TileHeader h;
    h.model = Model::Glo90;
    h.south = static_cast<std::int16_t>(south);
    h.west = static_cast<std::int16_t>(west);
    h.rows = 4;
    h.cols = 4;
    h.lat0 = south + 1.0;
    h.lon0 = west;
    h.dlat = 0.25;
    h.dlon = 0.25;
    const std::vector<std::int16_t> s(16, value);
    auto blob = encodeTile(h, s);
    REQUIRE(blob);
    return {reinterpret_cast<const char *>(blob->data()), static_cast<qsizetype>(blob->size())}; // NOLINT
}

/// A mirror with the given glo90 tiles; the manifest and index are generated.
struct Mirror {
    MockHttpServer http;
    std::map<TileKey, QByteArray> tiles;

    void publish()
    {
        QJsonObject list;
        for (const auto &[key, blob] : tiles) {
            list.insert(QString::fromStdString(tileName(key)),
                        QJsonObject{{"path", QString::fromStdString(tileRelPath(key))},
                                    {"bytes", static_cast<double>(blob.size())},
                                    {"sha256",
                                     QString::fromLatin1(
                                         QCryptographicHash::hash(blob, QCryptographicHash::Sha256).toHex())},
                                    {"min", 0},
                                    {"max", 0}});
            http.set("/v1/glo90/" + QByteArray::fromStdString(tileRelPath(key)), blob);
        }
        const QJsonObject manifest{{"format", "jetsked-elevation"},
                                   {"version", 1},
                                   {"model", "glo90"},
                                   {"resolution_arcsec", 3},
                                   {"source", "test"},
                                   {"generated", "now"},
                                   {"tiles", list}};
        http.set("/v1/glo90/manifest.json", QJsonDocument(manifest).toJson());
        http.set("/v1/index.json", R"({"format":"jetsked-elevation","version":1,"generated":"now",
            "notice":"NOTICE.txt","models":[{"model":"glo90","manifest":"glo90/manifest.json"}]})");
    }
};

} // namespace

TEST_CASE("tiles in a box", "[elevation][download]")
{
    CHECK(tilesInBox({54, 25, 55, 26}) == std::vector<TileKey>{{54, 25}});
    CHECK(tilesInBox({54.5, 25.5, 54.6, 25.6}) == std::vector<TileKey>{{54, 25}});
    CHECK(tilesInBox({53.5, 24.5, 55.0, 25.5}).size() == 4);
    CHECK(tilesInBox({-0.5, -0.5, 0.5, 0.5}).size() == 4);
    const auto wrap = tilesInBox({10, 179, 11, -179}); // across the antimeridian
    CHECK(wrap == std::vector<TileKey>{{10, 179}, {10, -180}});
    CHECK(tilesInBox({89.5, 0, 90, 1}) == std::vector<TileKey>{{89, 0}});
}

TEST_CASE("tiles near a station come first", "[elevation][download]")
{
    // Vilnius: N54E025 first, then its neighbours, the far corner last
    const auto keys = nearestFirst(tilesInBox({52, 23, 57, 28}), {.lat_deg = 54.68, .lon_deg = 25.28});
    REQUIRE(keys.size() == 25);
    CHECK(keys.front() == TileKey{54, 25});
    CHECK((keys.back() == TileKey{52, 27} || keys.back() == TileKey{52, 23} ||
           keys.back() == TileKey{56, 27} || keys.back() == TileKey{56, 23}));

    // a 500 km box covers the circle, also at high latitude and across 180°
    const auto box = boxAround({.lat_deg = 54.68, .lon_deg = 25.28}, 500.0);
    CHECK(box.min_lat_deg == Catch::Approx(54.68 - 4.4966).epsilon(1e-3));
    CHECK(box.max_lat_deg == Catch::Approx(54.68 + 4.4966).epsilon(1e-3));
    CHECK(box.max_lon_deg - 25.28 ==
          Catch::Approx(4.4966 / std::cos(59.1766 * std::numbers::pi / 180.0)).epsilon(1e-3));
    const auto pacific = boxAround({.lat_deg = 0.0, .lon_deg = 179.0}, 500.0);
    CHECK(pacific.min_lon_deg > pacific.max_lon_deg); // crosses the antimeridian
    const auto pole = boxAround({.lat_deg = 88.0, .lon_deg = 0.0}, 500.0);
    CHECK(pole.max_lat_deg == 90.0);
    CHECK(pole.min_lon_deg == -180.0);
}

TEST_CASE("downloading tiles from the mirror", "[elevation][download]")
{
    Mirror m;
    REQUIRE(m.http.isListening());
    m.tiles[{54, 25}] = makeTile(54, 25, 111);
    m.tiles[{54, 26}] = makeTile(54, 26, 222);
    m.publish();

    const QTemporaryDir tmp;
    const std::filesystem::path root = tmp.path().toStdString();
    Downloader dl(m.http.url(QStringLiteral("v1")), root); // base without trailing slash
    dl.setTimeoutMs(5000);

    // N54E024 is not published: open water.
    auto r = dl.fetch(Model::Glo90, {54.1, 24.5, 54.9, 26.5});
    REQUIRE(r);
    CHECK(r->requested == 3);
    CHECK(r->published == 2);
    CHECK(r->downloaded == 2);
    CHECK(r->failures.empty());
    CHECK(std::filesystem::exists(root / "glo90" / "manifest.json"));
    CHECK(std::filesystem::exists(root / "glo90" / "N54" / "N54E026.jskt"));
    for (const auto &req : m.http.requests())
        CHECK(req.headers.value("user-agent").startsWith("JetSked/"));

    SECTION("the tiles are usable")
    {
        TileStore store(root / "glo90", Model::Glo90);
        auto local = dl.localManifest(Model::Glo90);
        REQUIRE(local);
        std::set<TileKey> keys;
        for (const auto &[k, v] : local->tiles)
            keys.insert(k);
        store.setPublishedTiles(keys);
        CHECK(store.elevationAt({54.5, 25.5}).elevation_m == Catch::Approx(111));
        CHECK(store.elevationAt({54.5, 26.5}).elevation_m == Catch::Approx(222));
        CHECK(store.tile({54, 24}).state == TileStore::State::Water);
    }

    SECTION("an interrupted download resumes, nearest tiles first")
    {
        std::filesystem::remove(root / "glo90" / "N54" / "N54E026.jskt");
        m.http.clearRequests();
        auto again = dl.fetch(Model::Glo90, {54.1, 24.5, 54.9, 26.5}, {}, {},
                              jetsked::geo::GeoPoint{.lat_deg = 54.5, .lon_deg = 26.9});
        REQUIRE(again);
        CHECK(again->downloaded == 1); // only the missing one
        CHECK(again->up_to_date == 1);
        CHECK(m.http.count("/v1/glo90/N54/N54E025.jskt") == 0);
        CHECK(m.http.count("/v1/glo90/N54/N54E026.jskt") == 1);
    }

    SECTION("a second fetch downloads nothing")
    {
        m.http.clearRequests();
        auto again = dl.fetch(Model::Glo90, {54.1, 24.5, 54.9, 26.5});
        REQUIRE(again);
        CHECK(again->downloaded == 0);
        CHECK(again->up_to_date == 2);
        CHECK(m.http.count("/v1/glo90/N54/N54E025.jskt") == 0);
    }

    SECTION("a changed tile is replaced and an unpublished one removed")
    {
        m.tiles[{54, 25}] = makeTile(54, 25, 333);
        m.tiles.erase({54, 26});
        m.http.remove("/v1/glo90/N54/N54E026.jskt");
        m.publish();
        auto again = dl.fetch(Model::Glo90, {54.1, 24.5, 54.9, 26.5});
        REQUIRE(again);
        CHECK(again->downloaded == 1);
        CHECK(again->removed == 1);
        CHECK_FALSE(std::filesystem::exists(root / "glo90" / "N54" / "N54E026.jskt"));
        const TileStore store(root / "glo90", Model::Glo90);
        CHECK(store.elevationAt({54.5, 25.5}).elevation_m == Catch::Approx(333));
    }
}

TEST_CASE("bad tiles never reach the disk", "[elevation][download]")
{
    Mirror m;
    m.tiles[{54, 25}] = makeTile(54, 25, 111);
    m.tiles[{55, 25}] = makeTile(55, 25, 111);
    m.tiles[{56, 25}] = makeTile(56, 25, 111);
    m.publish();
    // N54E025: other bytes than the manifest says. N55E025: missing; the
    // qrz.lt server answers a missing file with a redirect. N56E025: the right
    // tile with trailing bytes.
    m.http.set("/v1/glo90/N54/N54E025.jskt", makeTile(54, 25, 999));
    m.http.set("/v1/glo90/N55/N55E025.jskt",
               MockHttpServer::Response{301, "moved", {{"Location", "/archive/N55E025.jskt/"}}});
    m.http.set("/v1/glo90/N56/N56E025.jskt", m.tiles[{56, 25}] + "trailing");

    const QTemporaryDir tmp;
    const std::filesystem::path root = tmp.path().toStdString();
    Downloader dl(m.http.url(QStringLiteral("v1/")), root);
    dl.setTimeoutMs(5000);
    auto r = dl.fetch(Model::Glo90, {54, 25, 57, 26});
    REQUIRE(r);
    CHECK(r->downloaded == 0);
    CHECK(r->failures.size() == 3);
    CHECK_FALSE(std::filesystem::exists(root / "glo90" / "N54" / "N54E025.jskt"));
    CHECK_FALSE(std::filesystem::exists(root / "glo90" / "N55" / "N55E025.jskt"));
    CHECK_FALSE(std::filesystem::exists(root / "glo90" / "N56" / "N56E025.jskt"));
}

TEST_CASE("index and manifest problems fail the fetch", "[elevation][download]")
{
    MockHttpServer http;
    const QTemporaryDir tmp;
    Downloader dl(http.url(QStringLiteral("v1/")), tmp.path().toStdString());
    dl.setTimeoutMs(5000);

    CHECK_FALSE(dl.fetch(Model::Glo90, {54, 25, 55, 26})); // no index at all

    http.set("/v1/index.json", R"({"format":"jetsked-elevation","version":1,"models":[]})");
    auto r = dl.fetch(Model::Glo90, {54, 25, 55, 26});
    REQUIRE_FALSE(r);
    CHECK(r.error().message.contains("does not offer"));

    http.set("/v1/index.json", R"({"format":"jetsked-elevation","version":1,
        "models":[{"model":"glo90","manifest":"glo90/manifest.json"}]})");
    http.set("/v1/glo90/manifest.json",
             R"({"format":"jetsked-elevation","version":1,"model":"glo30","tiles":{}})");
    CHECK_FALSE(dl.fetch(Model::Glo90, {54, 25, 55, 26}));
}

TEST_CASE("a stop request cancels the fetch", "[elevation][download]")
{
    Mirror m;
    m.tiles[{54, 25}] = makeTile(54, 25, 1);
    m.publish();
    const QTemporaryDir tmp;
    const Downloader dl(m.http.url(QStringLiteral("v1/")), tmp.path().toStdString());
    const std::stop_source stop;
    stop.request_stop();
    auto r = dl.fetch(Model::Glo90, {54, 25, 55, 26}, stop.get_token());
    REQUIRE_FALSE(r);
    CHECK(r.error().message.contains("cancel"));
}
