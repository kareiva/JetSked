// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/propagation/propagation_cache.h"

#include <catch2/catch_test_macros.hpp>

#include <QTemporaryDir>

#include <chrono>

using namespace jetsked::propagation;
using std::chrono::seconds;
using std::chrono::sys_seconds;

namespace {

PropagationPath path(double eps1, bool valid = true)
{
    return {{.p1 = {.lat_deg = 54.6872, .lon_deg = 25.2797},
             .h1_m = 150.0,
             .p2 = {.lat_deg = 52.52, .lon_deg = 13.405},
             .h2_m = 60.0},
            {.qrg_ghz = 0.144, .radius_km = 9554.0, .f1_clearance = 0.2, .step_m = 90.0},
            {.eps1_min_rad = eps1, .eps2_min_rad = 0.003},
            std::nullopt,
            valid};
}

} // namespace

TEST_CASE("one propagation cache per elevation model", "[propagation][cache]")
{
    CHECK(cacheFile(QStringLiteral("/data/jetsked"), jetsked::elevation::Model::Glo90) ==
          u"/data/jetsked/propagation/glo90.db3");
    CHECK(cacheFile(QStringLiteral("/data/jetsked"), jetsked::elevation::Model::Glo30)
              .endsWith(QStringLiteral("propagation/glo30.db3")));
}

TEST_CASE("propagation paths are cached by their full key", "[propagation][cache]")
{
    const QTemporaryDir tmp;
    auto cache = PropagationCache::open(cacheFile(tmp.path(), jetsked::elevation::Model::Glo90));
    REQUIRE(cache);
    CHECK(cache->database().userVersion() == 1);

    const PropagationPath p = path(0.002);
    auto miss = cache->findPath(p.endpoints(), p.settings());
    REQUIRE(miss);
    CHECK_FALSE(miss->has_value());

    REQUIRE(cache->storePath(p, sys_seconds{seconds{2'000'000'000}}));
    auto hit = cache->findPath(p.endpoints(), p.settings());
    REQUIRE(hit);
    REQUIRE(hit->has_value());
    CHECK((*hit)->eps.eps1_min_rad == 0.002);
    CHECK((*hit)->eps.eps2_min_rad == 0.003);
    CHECK((*hit)->last_updated == sys_seconds{seconds{2'000'000'000}});

    SECTION("an older result does not replace a newer one")
    {
        REQUIRE(cache->storePath(path(0.009), sys_seconds{seconds{1'000}}));
        CHECK(cache->findPath(p.endpoints(), p.settings()).value()->eps.eps1_min_rad == 0.002);
    }
    SECTION("a newer result replaces it; times after 2038 are fine")
    {
        REQUIRE(cache->storePath(path(0.004), sys_seconds{seconds{4'000'000'000}}));
        const auto row = *cache->findPath(p.endpoints(), p.settings()).value();
        CHECK(row.eps.eps1_min_rad == 0.004);
        CHECK(row.last_updated == sys_seconds{seconds{4'000'000'000}});
        CHECK(cache->pathCount().value() == 1);
    }
    SECTION("another setting is another row")
    {
        PropagationPath::Settings other = p.settings();
        other.qrg_ghz = 0.432;
        CHECK_FALSE(cache->findPath(p.endpoints(), other).value().has_value());
    }
    SECTION("invalid paths are not stored")
    {
        const PropagationPath bad = path(0.001, false);
        const PropagationPath::Endpoints e = bad.endpoints();
        REQUIRE(cache->storePath(bad, sys_seconds{seconds{5'000'000'000}}));
        CHECK(cache->pathCount().value() == 1);
        CHECK(cache->findPath(e, bad.settings()).value()->eps.eps1_min_rad == 0.002);
    }
}

TEST_CASE("horizon blobs round-trip", "[propagation][cache]")
{
    const QTemporaryDir tmp;
    auto cache = PropagationCache::open(tmp.filePath(QStringLiteral("h.db3")));
    REQUIRE(cache);
    const HorizonKey key{.position = {.lat_deg = 54.68, .lon_deg = 25.28},
                         .h_m = 160.0,
                         .dist_km = 100.0,
                         .qrg_ghz = 0.432,
                         .radius_km = 8919.4,
                         .f1_clearance = 0.4,
                         .step_m = 90.0};
    CHECK_FALSE(cache->findHorizon(key).value().has_value());
    const QByteArray blob("\x00\x01\x02horizon", 10);
    REQUIRE(cache->storeHorizon(key, blob, sys_seconds{seconds{10}}));
    CHECK(cache->findHorizon(key).value() == blob);
    REQUIRE(cache->storeHorizon(key, "newer", sys_seconds{seconds{20}}));
    CHECK(cache->findHorizon(key).value() == QByteArray("newer"));
    REQUIRE(cache->storeHorizon(key, "older", sys_seconds{seconds{15}}));
    CHECK(cache->findHorizon(key).value() == QByteArray("newer"));
}
