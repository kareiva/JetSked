// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/elevation/manifest.h"
#include "jetsked/elevation/model.h"
#include "jetsked/elevation/tile.h"
#include "jetsked/elevation/tile_store.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QTemporaryDir>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <vector>

using namespace jetsked::elevation;
using Catch::Approx;
using jetsked::geo::GeoPoint;

namespace {

std::span<const std::byte> asBytes(const std::string &s)
{
    return std::as_bytes(std::span(s.data(), s.size()));
}

std::vector<std::byte> fixture(const char *name)
{
    const std::filesystem::path p = std::filesystem::path(JETSKED_TEST_DATA_DIR) / "elevation" / name;
    std::ifstream in(p, std::ios::binary);
    const std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto b = asBytes(s);
    return {b.begin(), b.end()};
}

/// Linear test terrain: bilinear interpolation reproduces it exactly.
double terrain(double lat, double lon)
{
    return (1000.0 * (lat - 53.0)) + (500.0 * (lon - 24.0));
}

/// A Copernicus-style (pixel-is-point) 10 × 10 tile of terrain().
TileHeader copernicusHeader(int south, int west, Model m = Model::Glo90)
{
    TileHeader h;
    h.model = m;
    h.south = static_cast<std::int16_t>(south);
    h.west = static_cast<std::int16_t>(west);
    h.rows = 10;
    h.cols = 10;
    h.lat0 = south + 1.0;
    h.lon0 = west;
    h.dlat = 0.1;
    h.dlon = 0.1;
    return h;
}

void writeTile(const std::filesystem::path &dir, const TileHeader &h,
               const std::function<std::int16_t(double, double)> &f)
{
    std::vector<std::int16_t> s(static_cast<std::size_t>(h.rows) * h.cols);
    for (std::uint32_t r = 0; r < h.rows; ++r)
        for (std::uint32_t c = 0; c < h.cols; ++c)
            s[(static_cast<std::size_t>(r) * h.cols) + c] = f(h.lat0 - (r * h.dlat), h.lon0 + (c * h.dlon));
    auto blob = encodeTile(h, s);
    REQUIRE(blob);
    const std::filesystem::path p = dir / tileRelPath({.south = h.south, .west = h.west});
    std::filesystem::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary)
        .write(reinterpret_cast<const char *>(blob->data()),
               static_cast<std::streamsize>(blob->size())); // NOLINT
}

std::int16_t linear(double lat, double lon)
{
    return static_cast<std::int16_t>(std::lround(terrain(lat, lon)));
}

} // namespace

TEST_CASE("models map to upstream slots and step widths", "[elevation]")
{
    CHECK(model::name(Model::Glo30) == "glo30");
    CHECK(model::upstreamSlot(Model::Glo90) == "SRTM3");
    CHECK(model::parse("globe") == Model::Globe);
    CHECK_FALSE(model::parse("srtm3"));
    CHECK(model::fromId(3) == Model::Glo30);
    CHECK_FALSE(model::fromId(0));
    CHECK_FALSE(model::fromId(4));
    CHECK(model::defaultStepWidthM(Model::Globe) == 1000.0);
    CHECK(model::defaultStepWidthM(Model::Glo90) == 90.0);
    CHECK(model::defaultStepWidthM(Model::Glo30) == 30.0);
}

TEST_CASE("tile names", "[elevation]")
{
    CHECK(tileName({54, 25}) == "N54E025");
    CHECK(tileName({-12, -77}) == "S12W077");
    CHECK(tileName({0, 0}) == "N00E000");
    CHECK(tileRelPath({54, 25}) == "N54/N54E025.jskt");
    CHECK(parseTileName("S12W077") == TileKey{-12, -77});
    CHECK_FALSE(parseTileName("n54e025"));
    CHECK_FALSE(parseTileName("N54E25"));
    CHECK_FALSE(parseTileName("N90E000"));
    CHECK_FALSE(parseTileName("N00E180"));
    CHECK(tileKeyFor({54.68, 25.28}) == TileKey{54, 25});
    CHECK(tileKeyFor({-0.5, -0.5}) == TileKey{-1, -1});
    CHECK(tileKeyFor({90.0, 180.0}) == TileKey{89, 179});
}

TEST_CASE("CRC-32 matches zlib", "[elevation]")
{
    CHECK(crc32(asBytes("123456789")) == 0xCBF43926U);
    CHECK(crc32({}) == 0U);
}

TEST_CASE("tiles written by tools/elevation/build_tiles.py decode", "[elevation]")
{
    const auto data = fixture("N54E025_python.jskt");
    auto t = decodeTile(data);
    REQUIRE(t);
    const TileHeader &h = t->header();
    CHECK(h.model == Model::Glo90);
    CHECK(t->key() == TileKey{54, 25});
    CHECK(h.rows == 6);
    CHECK(h.cols == 8);
    CHECK(h.dlat == Approx(1.0 / 6));
    CHECK(h.min == -32767); // no-data excluded
    CHECK(h.max == 32767);
    CHECK(t->at(0, 0) == 32767);
    CHECK(t->at(0, 1) == -32767); // 16-bit wrap-around in the row delta
    CHECK(t->at(1, 3) == kNoData);
    CHECK(t->at(2, 4) == 200 + 40 - 50);
    CHECK(t->at(5, 7) == -400);

    // our encoder writes a tile the decoder reads back identically
    auto again = encodeTile(h, t->samples(), 9);
    REQUIRE(again);
    auto t2 = decodeTile(*again);
    REQUIRE(t2);
    CHECK(std::ranges::equal(t2->samples(), t->samples()));
    CHECK(t2->header().crc32 == h.crc32);
}

TEST_CASE("broken tiles are rejected", "[elevation]")
{
    const auto good = fixture("N54E025_python.jskt");
    REQUIRE(decodeTile(good));

    auto bad = good;
    bad[0] = std::byte{'X'};
    CHECK_FALSE(decodeTile(bad));

    bad = good;
    bad[4] = std::byte{2}; // version 2
    CHECK_FALSE(decodeTile(bad));

    bad = good;
    bad[6] = std::byte{9}; // unknown model
    CHECK_FALSE(decodeTile(bad));

    CHECK_FALSE(decodeTile(std::span(good).first(40)));
    CHECK_FALSE(decodeTile(std::span(good).first(good.size() - 1)));

    bad = good;
    bad.push_back(std::byte{0});
    CHECK_FALSE(decodeTile(bad));

    bad = good;
    bad[56] ^= std::byte{1}; // CRC field
    CHECK_FALSE(decodeTile(bad));

    bad = good;
    bad[12] = std::byte{7}; // rows: payload has the wrong sample count
    CHECK_FALSE(decodeTile(bad));

    bad = good;
    bad[12] = std::byte{0xFF};
    bad[13] = std::byte{0xFF};
    bad[14] = std::byte{0xFF}; // absurd size: refused before allocating
    CHECK_FALSE(decodeTile(bad));

    for (std::size_t i = jetsked::elevation::kTileHeaderSize; i < good.size(); ++i) {
        bad = good;
        bad[i] ^= std::byte{0x5A};
        CHECK_FALSE(decodeTile(bad)); // every payload corruption is caught
    }
}

TEST_CASE("bilinear sampling across tile edges", "[elevation]")
{
    const QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const std::filesystem::path dir = tmp.path().toStdString();
    for (int s = 53; s <= 55; ++s)
        for (int w = 24; w <= 26; ++w)
            writeTile(dir, copernicusHeader(s, w), linear);

    const TileStore store(dir, Model::Glo90);
    for (const GeoPoint p :
         {GeoPoint{.lat_deg = 54.68, .lon_deg = 25.28}, GeoPoint{.lat_deg = 54.03, .lon_deg = 25.97},
          GeoPoint{.lat_deg = 54.99, .lon_deg = 25.01}, GeoPoint{.lat_deg = 54.0, .lon_deg = 25.0},
          GeoPoint{.lat_deg = 54.95, .lon_deg = 25.95}, GeoPoint{.lat_deg = 54.5, .lon_deg = 25.999}}) {
        const auto s = store.elevationAt(p);
        INFO(p.lat_deg << ", " << p.lon_deg);
        REQUIRE(s.elevation_m);
        CHECK(*s.elevation_m == Approx(terrain(p.lat_deg, p.lon_deg)).margin(1e-6));
        CHECK_FALSE(s.incomplete);
    }
}

TEST_CASE("GLOBE-style pixel-is-area tiles", "[elevation]")
{
    const QTemporaryDir tmp;
    const std::filesystem::path dir = tmp.path().toStdString();
    for (int s = 53; s <= 55; ++s)
        for (int w = 24; w <= 26; ++w) {
            TileHeader h = copernicusHeader(s, w, Model::Globe);
            h.lat0 = s + 1.0 - 0.05; // centres half a cell in from the edges
            h.lon0 = w + 0.05;
            writeTile(dir, h, linear);
        }
    const TileStore store(dir, Model::Globe);
    for (const GeoPoint p :
         {GeoPoint{.lat_deg = 54.99, .lon_deg = 25.01}, GeoPoint{.lat_deg = 54.01, .lon_deg = 25.99},
          GeoPoint{.lat_deg = 54.5, .lon_deg = 25.5}}) {
        const auto s = store.elevationAt(p);
        REQUIRE(s.elevation_m);
        CHECK(*s.elevation_m == Approx(terrain(p.lat_deg, p.lon_deg)).margin(1e-6));
    }
}

TEST_CASE("missing tiles, no-data and the glo30 to glo90 fallback", "[elevation]")
{
    const QTemporaryDir tmp;
    const std::filesystem::path root = tmp.path().toStdString();
    // glo90 covers N54E025; glo30 has only N54E024, whose east half is no-data.
    writeTile(root / "glo90", copernicusHeader(54, 25), linear);
    writeTile(root / "glo30", copernicusHeader(54, 24, Model::Glo30), [](double /*lat*/, double lon) {
        return lon >= 24.5 ? kNoData : static_cast<std::int16_t>(7);
    });

    TileStore glo30(root / "glo30", Model::Glo30);
    const TileStore glo90(root / "glo90", Model::Glo90);
    const ElevationSource src({&glo30, &glo90});

    SECTION("a glo30 tile absent from its manifest uses glo90")
    {
        glo30.setPublishedTiles(std::set<TileKey>{{.south = 54, .west = 24}});
        const auto s = src.elevationAt({.lat_deg = 54.5, .lon_deg = 25.5});
        CHECK(s.elevation_m == Approx(terrain(54.5, 25.5)));
        CHECK(s.complete);
    }
    SECTION("no-data falls through; nothing anywhere is open water")
    {
        CHECK(src.elevationAt({54.5, 24.8}).elevation_m == 0.0); // glo30 no-data, glo90 has no tile
        CHECK(src.elevationAt({54.5, 24.2}).elevation_m == Approx(7.0));
        CHECK(src.elevationAt({10.0, 10.0}).elevation_m == 0.0);
        CHECK(src.elevationAt({10.0, 10.0}).complete);
    }
    SECTION("a published tile that is not on disk marks the result incomplete")
    {
        glo30.setPublishedTiles(std::set<TileKey>{{.south = 54, .west = 24}, {.south = 10, .west = 10}});
        const auto s = src.elevationAt({.lat_deg = 10.5, .lon_deg = 10.5});
        CHECK(s.elevation_m == 0.0);
        CHECK_FALSE(s.complete);
    }
    SECTION("a corrupt tile marks the result incomplete")
    {
        const std::filesystem::path p = root / "glo30" / tileRelPath({.south = 20, .west = 20});
        std::filesystem::create_directories(p.parent_path());
        std::ofstream(p) << "not a tile";
        CHECK_FALSE(src.elevationAt({20.5, 20.5}).complete);
    }
}

TEST_CASE("the tile cache evicts but keeps answering", "[elevation]")
{
    const QTemporaryDir tmp;
    const std::filesystem::path dir = tmp.path().toStdString();
    for (int w = 24; w <= 26; ++w)
        writeTile(dir, copernicusHeader(54, w), linear);
    const TileStore store(dir, Model::Glo90, 1); // keeps a single tile
    for (int round = 0; round < 3; ++round)
        for (const double lon : {24.5, 25.5, 26.5})
            CHECK(store.elevationAt({54.5, lon}).elevation_m == Approx(terrain(54.5, lon)));
}

TEST_CASE("manifest parsing", "[elevation]")
{
    const std::string sha(64, 'a');
    const auto json = [&](const std::string &path, const std::string &hash = std::string(64, 'a')) {
        return QByteArray::fromStdString(
            R"({"format":"jetsked-elevation","version":1,"model":"glo90","resolution_arcsec":3,)"
            R"("source":"Copernicus","generated":"2026-12-12T21:00:00Z","tiles":{"N54E025":{"path":")" +
            path + R"(","bytes":1234,"sha256":")" + hash + R"(","min":-5,"max":293}}})");
    };
    auto m = parseManifest(json("N54/N54E025.jskt"));
    REQUIRE(m);
    CHECK(m->model == Model::Glo90);
    CHECK(m->resolution_arcsec == 3);
    REQUIRE(m->tiles.size() == 1);
    const ManifestTile &t = m->tiles.at({.south = 54, .west = 25});
    CHECK(t.bytes == 1234);
    CHECK(t.min == -5);
    CHECK(t.max == 293);

    CHECK_FALSE(parseManifest(json("../../../.bashrc")));
    CHECK_FALSE(parseManifest(json("N54/N54E026.jskt")));
    CHECK_FALSE(parseManifest(json("N54/N54E025.jskt", std::string(64, 'G'))));
    CHECK_FALSE(parseManifest(json("N54/N54E025.jskt", sha.substr(1))));
    CHECK_FALSE(parseManifest(R"({"format":"jetsked-elevation","version":2,"model":"glo90","tiles":{}})"));
    CHECK_FALSE(parseManifest(R"({"format":"other","version":1,"model":"glo90","tiles":{}})"));
    CHECK_FALSE(parseManifest(R"({"format":"jetsked-elevation","version":1,"model":"aster1","tiles":{}})"));
    CHECK_FALSE(parseManifest("not json"));
}

TEST_CASE("index parsing and manifest diffs", "[elevation]")
{
    auto idx = parseIndex(R"({"format":"jetsked-elevation","version":1,"generated":"x","notice":"NOTICE.txt",
        "models":[{"model":"glo90","manifest":"glo90/manifest.json","tiles":2,"bytes":10},
                  {"model":"aster1","manifest":"aster1/manifest.json"}]})");
    REQUIRE(idx);
    REQUIRE(idx->models.size() == 1); // unknown models are skipped
    CHECK(idx->models[0].model == Model::Glo90);
    CHECK_FALSE(parseIndex(R"({"format":"jetsked-elevation","version":1,
        "models":[{"model":"glo90","manifest":"../x.json"}]})"));

    Manifest a;
    Manifest b;
    a.tiles[{.south = 1, .west = 1}] = {
        .path = "N01/N01E001.jskt", .bytes = 1, .sha256 = std::string(64, 'a'), .min = 0, .max = 0};
    a.tiles[{.south = 2, .west = 2}] = {
        .path = "N02/N02E002.jskt", .bytes = 1, .sha256 = std::string(64, 'b'), .min = 0, .max = 0};
    b.tiles[{.south = 2, .west = 2}] = {
        .path = "N02/N02E002.jskt", .bytes = 1, .sha256 = std::string(64, 'c'), .min = 0, .max = 0};
    b.tiles[{.south = 3, .west = 3}] = {
        .path = "N03/N03E003.jskt", .bytes = 1, .sha256 = std::string(64, 'd'), .min = 0, .max = 0};
    const ManifestDiff d = diffManifests(a, b);
    CHECK(d.fetch == std::vector<TileKey>{{2, 2}, {3, 3}});
    CHECK(d.remove == std::vector<TileKey>{{1, 1}});
}
