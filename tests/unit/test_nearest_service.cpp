// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/core/geo.h"
#include "jetsked/core/maidenhead.h"
#include "jetsked/net/nearest_service.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QTemporaryDir>

using namespace jetsked;
using namespace jetsked::net;
using Catch::Approx;

namespace {

NearestService::Config flat()
{
    NearestService::Config c;
    c.settings.best_case_elevation = false;
    return c;
}

PathQuery query(Band band = Band::B144M)
{
    return {.band = band, .my = {.call = "xx1aa", .loc = "jo50vs"}, .dx = {.call = "XX2BB", .loc = "JN59"}};
}

} // namespace

TEST_CASE("requests are checked", "[net][nearest]")
{
    NearestService s(flat());
    CHECK_FALSE(s.path(query(Band::None)));
    CHECK_FALSE(s.path(query(Band::All)));
    auto q = query();
    q.my.call = "X";
    CHECK_FALSE(s.path(q));
    q = query();
    q.dx.loc = "ZZ99";
    CHECK_FALSE(s.path(q));
}

TEST_CASE("a path from locators alone", "[net][nearest]")
{
    NearestService s(flat());
    const auto r = s.path(query());
    REQUIRE(r);
    CHECK(r->complete);
    CHECK(r->my.site.location.call == "XX1AA");
    CHECK(r->my.qrv.antenna_height_m == 10.0); // upstream's default
    CHECK(r->my.antennaAslM() == 10.0);        // flat terrain at 0 m
    const auto my = maidenhead::toLatLon("JO50VS").value();
    const auto dx = maidenhead::toLatLon("JN59").value();
    CHECK(r->path.distanceKm() == Approx(geo::distanceKm(my, dx)).epsilon(1e-9));
    // D33: the band's own K-factor and clearance
    CHECK(r->band_setting.k_factor == defaultBandSetting(Band::B144M).k_factor);
    CHECK(s.path(query(Band::B432M))->band_setting.k_factor == defaultBandSetting(Band::B432M).k_factor);
}

TEST_CASE("stations and paths are kept in the data directory", "[net][nearest]")
{
    const QTemporaryDir dir;
    auto c = flat();
    c.data_dir = dir.path();
    NearestService s(c);
    REQUIRE(s.path(query()));
    auto db = stations::StationDatabase::open(stations::StationDatabase::defaultFile(dir.path()));
    REQUIRE(db);
    CHECK(db->locationCount().value() == 2);
    CHECK(db->find("XX2BB"));
    // a second request comes from the cache and gives the same path
    const auto again = s.path(query());
    REQUIRE(again);
    CHECK(again->path.distanceKm() == Approx(s.path(query())->path.distanceKm()));
}

TEST_CASE("without a plane cache there are no planes", "[net][nearest]")
{
    NearestService s(flat());
    const auto r = s.nearest(query(), std::chrono::system_clock::now());
    REQUIRE(r);
    CHECK(r->planes.empty());
}
