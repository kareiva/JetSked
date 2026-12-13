// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Hand-made fixtures in tests/data/settings/ (fake values only).

#include "jetsked/appcore/settings_import.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QFile>

using namespace jetsked;
using namespace jetsked::appcore;
using Catch::Approx;

namespace {

QByteArray fixture(const char *name)
{
    QFile f(QStringLiteral(JETSKED_TEST_DATA_DIR "/settings/%1").arg(QString::fromLatin1(name)));
    REQUIRE(f.open(QIODevice::ReadOnly));
    return f.readAll();
}

} // namespace

TEST_CASE("settings import: Windows user.config", "[appcore][import]")
{
    Settings base;
    base.web_port = 1234;
    const auto r = importUserConfig(fixture("user.config"), base);
    REQUIRE(r);
    // Settings fields
    CHECK(r->settings.elevation_model == QStringLiteral("glo30")); // SRTM1
    CHECK_FALSE(r->settings.best_case_elevation);
    CHECK(r->settings.server_name == QStringLiteral("XS")); // not the other section's value
    CHECK(r->settings.server_udp_port == 9873);
    CHECK(r->settings.web_port == 1234); // 99999 is no port: kept
    CHECK(r->warnings.contains(QStringLiteral("Webserver_Port: unusable value")));
    CHECK(r->settings.web_address == QStringLiteral("127.0.0.1"));
    // proposed fields
    CHECK(r->my_call == "XX1AA");
    REQUIRE(r->my_position);
    CHECK(r->my_position->lat_deg == Approx(50.7708));
    REQUIRE(r->dx_position);
    CHECK(r->dx_position->lon_deg == Approx(11.0));
    CHECK(r->band == Band::B432M);
    CHECK(r->my_calls == std::vector<std::string>{"XX1AA", "XX1AA/P"});
    CHECK(r->path_max_length_km == 900.0);
    CHECK(r->planes.nearest.max_alt_m == 11'000.0);
    CHECK(r->planes.nearest.max_delta_m == 1'000.0); // not in the file
    CHECK(r->planes.nearest.max_radius_km == 250.0);
    CHECK(r->planes.filter.min_alt_m == 3'000.0);
    CHECK(r->planes.filter.min_category == PlaneCategory::Medium);
    CHECK(r->planes.position_ttl == std::chrono::minutes(3));
    CHECK(r->planes.alarm.enabled);
    CHECK(r->planes.alarm.distance_km == 75.5);
    CHECK(r->watchlist_max_count == 50);
    CHECK(r->watchlist_sync_with_kst);
    REQUIRE(r->watchlist.size() == 2);
    CHECK(r->watchlist[0] == WatchlistItem{.call = "XX3CC", .loc = "JO62QM", .checked = true});
    CHECK(r->watchlist[1].out_of_range);
    // secrets only in the secrets map; identifiers not at all
    CHECK(r->secrets.size() == 1);
    CHECK(r->secrets.at(QString(kImportThunderforestKey)) == QStringLiteral("fake-thunderforest-key-0000"));
    CHECK_FALSE(r->imported.contains(QStringLiteral("AirScout_Instance_ID")));
}

TEST_CASE("settings import: Mono JSON", "[appcore][import]")
{
    const auto r = importMonoJson(fixture("AirScout.Properties.Settings.json"));
    REQUIRE(r);
    CHECK(r->my_call == "XX1AA");
    CHECK(r->band == Band::B144M); // enum as a number
    CHECK(r->my_position);
    CHECK_FALSE(r->dx_position); // latitude 95
    CHECK(r->warnings.contains(QStringLiteral("DXLat/DXLon: unusable value")));
    CHECK(r->planes.nearest.max_alt_m == 12'000.0);
    CHECK(r->planes.nearest.max_delta_m == 800.0);
    CHECK(r->planes.filter.min_category == PlaneCategory::Heavy);
    CHECK_FALSE(r->planes.alarm.enabled);
    CHECK(r->settings.elevation_model == QStringLiteral("globe"));
    CHECK(r->settings.server_name == QStringLiteral("AS")); // "has space" is refused
    CHECK(r->settings.web_port == 9881);
    CHECK_FALSE(r->watchlist_activated);
    CHECK(r->my_calls == std::vector<std::string>{"XX1AA"});
    REQUIRE(r->watchlist.size() == 1); // ZZ99 is no locator
    CHECK(r->watchlist[0].selected);
    CHECK(r->secrets.empty());
}

TEST_CASE("settings import: OpenSky plugin secret", "[appcore][import]")
{
    ImportResult r;
    REQUIRE(importOpenSkyConfig(fixture("OpenSky.cfg"), r));
    CHECK(r.opensky_client_id == "xx1aa-api-client");
    CHECK(r.secrets.at(QString(kImportOpenSkySecret)) == QStringLiteral("fake-client-secret-0000"));
    CHECK_FALSE(importOpenSkyConfig("<OtherSettings/>", r));
}

TEST_CASE("settings import: broken files", "[appcore][import]")
{
    CHECK_FALSE(importUserConfig("<configuration><userSettings/></configuration>"));
    CHECK_FALSE(importUserConfig("<configuration><AirScout.Properties.Settings>"));
    CHECK_FALSE(importMonoJson("[1, 2]"));
    CHECK_FALSE(importMonoJson("{"));
    const auto empty = importMonoJson("{}");
    REQUIRE(empty);
    CHECK(empty->imported.isEmpty());
    CHECK(empty->settings == Settings{});
}
