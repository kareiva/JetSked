// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Fake callsigns only (XX prefix; docs/privacy.md).

#include "jetsked/core/maidenhead.h"
#include "jetsked/stations/station_db.h"
#include "jetsked/stations/station_site.h"

#include <catch2/catch_test_macros.hpp>

#include <QTemporaryDir>

#include <algorithm>
#include <cmath>

using namespace jetsked::stations;
using jetsked::Band;
using jetsked::elevation::ElevationSource;
using jetsked::geo::GeoPoint;
using std::chrono::seconds;

namespace {

constexpr Timestamp kT0{seconds{1'800'000'000}};

struct TempDb {
    QTemporaryDir dir;
    StationDatabase db = StationDatabase::open(dir.filePath(QStringLiteral("stations.db3"))).value();
};

} // namespace

TEST_CASE("locations are normalised and validated", "[stations]")
{
    const auto l = locationFromLoc(" xx0aaa ", "jo50vs", kT0);
    REQUIRE(l);
    CHECK(l->call == "XX0AAA");
    CHECK(l->loc == "JO50VS");
    CHECK(l->source == GeoSource::FromLoc);
    CHECK(l->position == jetsked::maidenhead::toLatLon("JO50VS").value());
    CHECK_FALSE(locationFromLoc("X", "JO50vs", kT0));
    CHECK_FALSE(locationFromLoc("XX0AAA", "ZZ99", kT0));

    const auto p = locationFromPosition("XX0AAA", {.lat_deg = 54.6872, .lon_deg = 25.2797}, kT0);
    REQUIRE(p);
    CHECK(p->loc == "KO24PQ");
    CHECK(p->source == GeoSource::FromUser);
    CHECK_FALSE(locationFromPosition("XX0AAA", {.lat_deg = 91.0, .lon_deg = 0.0}, kT0));
}

TEST_CASE("find, findOrCreate and the newest location", "[stations]")
{
    TempDb t;
    CHECK_FALSE(t.db.find("XX0AAA").value());
    const Location a = t.db.findOrCreate("XX0AAA", "JO50vs", kT0).value();
    CHECK(t.db.findOrCreate("xx0aaa", "JO50VS", kT0 + seconds{60}).value() == a); // found, not recreated
    const Location b = t.db.findOrCreate("XX0AAA", "KO24pq", kT0 + seconds{120}).value();
    CHECK(t.db.locationCount().value() == 2);
    CHECK(t.db.find("XX0AAA").value() == b); // most recent
    CHECK(t.db.find("XX0AAA", "jo50vs").value() == a);
    const auto all = t.db.findAll("XX0AAA").value();
    REQUIRE(all.size() == 2);
    CHECK(all[0] == b);
    CHECK_FALSE(t.db.findOrCreate("XX0AAA", "not a loc"));
}

TEST_CASE("findOrUpdateOrCreate moves a station within its square", "[stations]")
{
    TempDb t;
    const GeoPoint p1{.lat_deg = 54.6872, .lon_deg = 25.2797};
    const GeoPoint p2{.lat_deg = 54.6880, .lon_deg = 25.2800}; // same KO24PQ
    const Location a = t.db.findOrUpdateOrCreate("XX0AAA", p1, kT0).value();
    CHECK(a.position == p1);
    // positions round-trip exactly: upstream stored floats and always rewrote (D25)
    CHECK(t.db.findOrUpdateOrCreate("XX0AAA", p1, kT0 + seconds{60}).value().last_updated == kT0);
    const Location b = t.db.findOrUpdateOrCreate("XX0AAA", p2, kT0 + seconds{120}).value();
    CHECK(b.position == p2);
    CHECK(b.last_updated == kT0 + seconds{120});
    CHECK(t.db.locationCount().value() == 1);
}

TEST_CASE("insertOrUpdateIfNewer keeps the newest row", "[stations]")
{
    TempDb t;
    Location l = locationFromLoc("XX0AAA", "JO50vs", kT0).value();
    CHECK(t.db.insertOrUpdateIfNewer(l).value());
    l.position.lat_deg += 0.001;
    CHECK_FALSE(t.db.insertOrUpdateIfNewer(l).value()); // same time: kept
    l.last_updated += seconds{1};
    CHECK(t.db.insertOrUpdateIfNewer(l).value());
    CHECK(t.db.find("XX0AAA", "JO50VS").value()->position == l.position);
}

TEST_CASE("QRV rows, defaults and deletion", "[stations]")
{
    TempDb t;
    const Location l = t.db.findOrCreate("XX0AAA", "JO50vs", kT0).value();
    // upstream's defaults are not stored
    const Qrv d = t.db.qrvOrDefault("XX0AAA", "JO50VS", Band::B432M).value();
    CHECK(d == defaultQrv("XX0AAA", "JO50VS", Band::B432M));
    CHECK(d.antenna_height_m == 10.0);
    CHECK(d.antenna_gain_dbi == 15.0);
    CHECK(d.power_w == 100.0);
    CHECK(defaultQrv("XX0AAA", "JO50VS", Band::B10G).power_w == 5.0);
    CHECK(defaultQrv("XX0AAA", "JO50VS", Band::B76G).antenna_gain_dbi == 45.0);
    CHECK(t.db.qrvCount().value() == 0);

    Qrv q = d;
    q.band = Band::B144M;
    q.antenna_height_m = 25.0;
    q.last_updated = kT0;
    REQUIRE(t.db.putQrv(q));
    CHECK(t.db.qrvOrDefault("xx0aaa", "jo50vs", Band::B144M).value().antenna_height_m == 25.0);
    CHECK(t.db.findQrv("XX0AAA", "", Band::B144M).value()); // any locator
    CHECK_FALSE(t.db.findQrv("XX0AAA", "KO24PQ", Band::B144M).value());
    // an 8-character locator shares the 6-character QRV row (upstream Substring(0, 6))
    CHECK(t.db.findQrv("XX0AAA", "JO50VS48", Band::B144M).value());
    // a 4-character locator works (upstream threw, D25)
    const Qrv four{.call = "XX0AAA",
                   .loc = "JO50",
                   .band = Band::B50M,
                   .antenna_height_m = 5,
                   .antenna_gain_dbi = 3,
                   .power_w = 100,
                   .last_updated = kT0};
    CHECK(t.db.putQrv(four));
    CHECK_FALSE(t.db.putQrv(Qrv{.call = "XX0AAA",
                                .loc = "JO50VS",
                                .band = Band::None,
                                .antenna_height_m = 1,
                                .antenna_gain_dbi = 0,
                                .power_w = 1,
                                .last_updated = kT0}));
    CHECK_FALSE(t.db.putQrv(Qrv{.call = "XX0AAA",
                                .loc = "JO50VS",
                                .band = Band::B144M,
                                .antenna_height_m = -1,
                                .antenna_gain_dbi = 0,
                                .power_w = 1,
                                .last_updated = kT0}));
    CHECK(t.db.qrvs("XX0AAA").value().size() == 2);

    CHECK(t.db.remove("XX0AAA", l.loc).value() == 1);
    CHECK(t.db.qrvs("XX0AAA", "JO50VS").value().empty());
    CHECK(t.db.qrvCount().value() == 1); // the JO50 row stays
    CHECK(t.db.remove("XX0AAA").value() == 0);
}

TEST_CASE("best-case elevation uses the highest point of the square", "[stations][elevation]")
{
    const GeoPoint peak{.lat_deg = 50.7600, .lon_deg = 11.8000}; // inside JO50VS
    const auto terrain = [&](const GeoPoint &p) {
        const double d = std::hypot(p.lat_deg - peak.lat_deg, p.lon_deg - peak.lon_deg);
        return ElevationSource::Sample{.elevation_m = std::max(0.0, 500.0 - (20'000.0 * d)),
                                       .complete = true};
    };
    const Location centre = locationFromLoc("XX0AAA", "JO50vs", kT0).value();
    const StationSite flat = resolveSite(centre, terrain, false, 90.0);
    CHECK_FALSE(flat.best_case);
    CHECK(flat.location.position == centre.position);

    const StationSite best = resolveSite(centre, terrain, true, 90.0);
    CHECK(best.best_case);
    CHECK(best.location.source == GeoSource::FromBest);
    CHECK(best.elevation_m > 480.0);
    CHECK(best.elevation_m > flat.elevation_m);
    CHECK(jetsked::maidenhead::fromLatLon(best.location.position, false, 3) == "JO50VS");

    // an exact position is never moved
    const Location exact =
        locationFromPosition("XX0AAA", {.lat_deg = 50.7701, .lon_deg = 11.7801}, kT0).value();
    CHECK_FALSE(resolveSite(exact, terrain, true, 90.0).best_case);
}
