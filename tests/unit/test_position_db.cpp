// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/aircraft/position_db.h"
#include "jetsked/core/geo.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QTemporaryDir>

using namespace jetsked;
using namespace jetsked::aircraft;
using Catch::Approx;
using std::chrono::seconds;

namespace {

constexpr PositionDatabase::Clock::time_point kT0{seconds{1'800'000'000}};

PlaneInfo plane(const std::string &hex, PositionDatabase::Clock::time_point t, double lon)
{
    PlaneInfo p;
    p.time = t;
    p.hex = hex;
    p.call = "XXA101";
    p.position = {.lat_deg = 50.0, .lon_deg = lon};
    p.alt_m = 10'000.0;
    p.track_deg = 90.0;
    p.speed_mps = 200.0;
    return p;
}

} // namespace

TEST_CASE("positions are recorded and replayed", "[aircraft][positions]")
{
    const QTemporaryDir dir;
    auto db = PositionDatabase::open(dir.filePath(QStringLiteral("positions.db3")));
    REQUIRE(db);
    CHECK_FALSE(db->span().value());
    const PlaneInfo bad = plane("XYZ", kT0, 11.0);
    const std::vector<PlaneInfo> batch{plane("aa0001", kT0, 11.0), plane("AA0001", kT0 + seconds{10}, 11.03),
                                       plane("AA0002", kT0, 12.0), bad};
    CHECK(db->record(batch).value() == 3);
    CHECK(db->record(batch).value() == 0); // same hex and second: kept once
    CHECK(db->count().value() == 3);

    // SI in, SI out (the table holds feet and knots, as upstream)
    const auto track = db->byHex("AA0001", kT0, kT0 + seconds{60}).value();
    REQUIRE(track.size() == 2);
    CHECK(track[0].alt_m == Approx(10'000.0));
    CHECK(track[0].speed_mps == Approx(200.0));
    CHECK(track[1].position.lon_deg == Approx(11.03));

    const auto latest = db->latest(kT0 + seconds{70}, seconds{300}).value();
    REQUIRE(latest.size() == 2);
    CHECK(latest[0].hex == "AA0001");
    CHECK(latest[0].time == kT0 + seconds{70});
    // moved 60 s × 200 m/s east of its last position
    CHECK(geo::distanceKm({.lat_deg = 50.0, .lon_deg = 11.03}, latest[0].position) ==
          Approx(12.0).epsilon(1e-6));
    CHECK(db->latest(kT0 + seconds{400}, seconds{300}).value().empty());

    const auto span = db->span().value();
    REQUIRE(span);
    CHECK(span->first == kT0);
    CHECK(span->second == kT0 + seconds{10});
    CHECK(db->removeOlderThan(kT0 + seconds{5}).value() == 2);
    CHECK(db->count().value() == 1);
}
