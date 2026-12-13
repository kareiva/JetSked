// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// adsb.lol and OpenSky against a mock server. The adsb.lol response is a
// recorded ODbL fixture; the OpenSky data is hand-made (docs/plane-feeds.md:
// never record OpenSky data).

#include "jetsked/aircraft/plane_cache.h"
#include "jetsked/planefeeds/adsblol_feed.h"
#include "jetsked/planefeeds/feed_runner.h"
#include "jetsked/planefeeds/opensky_feed.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QUrlQuery>

#include <filesystem>

#include "mock_http_server.h"

using namespace jetsked;
using namespace jetsked::planefeeds;
using Catch::Approx;

namespace {

QByteArray fixture(const char *name)
{
    QFile f(QString::fromStdString((std::filesystem::path(JETSKED_TEST_DATA_DIR) / "feeds" / name).string()));
    REQUIRE(f.open(QIODevice::ReadOnly));
    return f.readAll();
}

// hand-made state vectors: one cruising, one on the ground, one without a position
constexpr const char *kStates = R"({"time":1800000000,"states":[
 ["4ca1f3","XXA101  ","Ireland",1799999998,1799999999,25.30,54.70,10972.8,false,230.5,271.0,-1.3,null,11200.0,"1000",false,0,4],
 ["4ca1f4","XXA102  ","Ireland",1799999998,1799999999,25.10,54.60,null,true,5.0,90.0,null,null,null,"1000",false,0,0],
 ["4ca1f5","XXA103  ","Ireland",null,1799999999,null,null,9000.0,false,200.0,10.0,0.0,null,9100.0,"1000",false,0,6]
]})";

const FeedArgs kArgs{
    .area = {.min_lat_deg = 50.2, .min_lon_deg = 17.4, .max_lat_deg = 59.2, .max_lon_deg = 33.2},
    .my = {.lat_deg = 54.7, .lon_deg = 25.3},
    .min_alt_m = 0.0,
    .max_alt_m = 15'000.0};

} // namespace

TEST_CASE("adsb.lol asks for a circle around the area", "[feeds][adsblol]")
{
    const AdsbLolFeed feed(QUrl(QStringLiteral("https://api.adsb.lol")));
    const QUrl url = feed.pointUrl(kArgs);
    CHECK(url.host() == u"api.adsb.lol");
    CHECK(url.path().startsWith(u"/v2/point/54.7000/25.3000/"));
    CHECK(url.path().endsWith(u"/250")); // a 500 km box needs more than 250 NM: capped
    const FeedArgs small{
        .area = {.min_lat_deg = 54.5, .min_lon_deg = 25.0, .max_lat_deg = 54.9, .max_lon_deg = 25.6},
        .my = {},
        .min_alt_m = 0.0,
        .max_alt_m = 15'000.0};
    CHECK(feed.pointUrl(small).path().endsWith(u"/25")); // at least 25 NM
    CHECK_FALSE(feed.disclaimer().isEmpty());            // ODbL: shown before first use
    CHECK(feed.minimumInterval() >= std::chrono::seconds{180});
}

TEST_CASE("adsb.lol over HTTP", "[feeds][adsblol][http]")
{
    test::MockHttpServer server;
    REQUIRE(server.isListening());
    server.set("/v2/point/54.7000/25.3000/250", fixture("adsblol/point_frankfurt_25nm.json"));
    aircraft::PlaneCache cache;
    FeedRunner runner(std::make_unique<AdsbLolFeed>(server.url()), cache);
    const FeedStatus s = runner.pollOnce(kArgs);
    CHECK(s.error.isEmpty());
    CHECK(s.accepted > 0);
    REQUIRE(server.requests().size() == 1);
    CHECK(server.requests().front().headers.value("user-agent").startsWith("Qt/"));
    CHECK_FALSE(server.requests().front().headers.contains("x-api-key"));
}

TEST_CASE("OpenSky state vectors are converted", "[feeds][opensky]")
{
    const auto r = parseOpenSkyStates(kStates);
    REQUIRE(r);
    REQUIRE(r->size() == 2); // the one without a position is skipped
    const auto &a = r->at(0);
    CHECK(a.plane.hex == "4CA1F3");
    CHECK(a.plane.call == "XXA101");
    CHECK(a.plane.alt_m == Approx(10972.8)); // barometric, already metres
    CHECK(a.plane.speed_mps == Approx(230.5));
    CHECK(a.plane.track_deg == Approx(271.0));
    CHECK(a.plane.category == PlaneCategory::Medium);
    CHECK_FALSE(a.on_ground);
    CHECK(r->at(1).on_ground);
    CHECK(parseOpenSkyStates(R"({"time":1800000000,"states":null})")->empty());
    CHECK_FALSE(parseOpenSkyStates("not json"));
}

TEST_CASE("OpenSky logs in with the client credentials and reuses the token", "[feeds][opensky][http]")
{
    test::MockHttpServer server;
    REQUIRE(server.isListening());
    server.set("/token", R"({"access_token":"tok-1","expires_in":1800,"token_type":"Bearer"})");
    server.set("/api/states/all", QByteArray(kStates));
    const OpenSkyEndpoints ep{.token = server.url(QStringLiteral("token")),
                              .api = server.url(QStringLiteral("api/"))};
    aircraft::PlaneCache cache;
    FeedRunner runner(
        std::make_unique<OpenSkyFeed>(QStringLiteral("xx-client"), QStringLiteral("s3cr&t"), ep), cache);
    const FeedStatus s = runner.pollOnce(kArgs);
    CHECK(s.error.isEmpty());
    CHECK(s.accepted == 1);
    REQUIRE(server.requests().size() == 2);
    const auto &login = server.requests().at(0);
    CHECK(login.method == "POST");
    CHECK(login.body == "grant_type=client_credentials&client_id=xx-client&client_secret=s3cr%26t");
    const auto &states = server.requests().at(1);
    CHECK(states.headers.value("authorization") == "Bearer tok-1");
    const QUrlQuery q(QUrl(QString::fromLatin1(states.path)).query());
    CHECK(q.queryItemValue(QStringLiteral("lamin")) == u"50.2000");
    CHECK(q.queryItemValue(QStringLiteral("lomax")) == u"33.2000");

    // the token is kept for the next poll
    server.clearRequests();
    CHECK(runner.pollOnce(kArgs).error.isEmpty());
    CHECK(server.requests().size() == 1);
}

TEST_CASE("OpenSky reports a wrong login and missing credentials", "[feeds][opensky][http]")
{
    test::MockHttpServer server;
    server.set("/token", test::MockHttpServer::Response{401, R"({"error":"invalid_client"})", {}});
    const OpenSkyEndpoints ep{.token = server.url(QStringLiteral("token")),
                              .api = server.url(QStringLiteral("api/"))};
    OpenSkyFeed wrong(QStringLiteral("xx-client"), QStringLiteral("bad"), ep);
    const auto r = wrong.poll(kArgs, {});
    REQUIRE_FALSE(r);
    CHECK(r.error().message.contains(u"client ID and secret"));
    CHECK_FALSE(r.error().message.contains(u"bad")); // the secret is never shown

    OpenSkyFeed none({}, {}, ep);
    server.clearRequests();
    CHECK_FALSE(none.poll(kArgs, {}));
    CHECK(server.requests().isEmpty()); // nothing sent without credentials
    CHECK_FALSE(none.disclaimer().isEmpty());
    CHECK_FALSE(none.settings().contains(QStringLiteral("client_secret")));
}

TEST_CASE("OpenSky drops planes outside the radius", "[feeds][opensky][http]")
{
    // hand-made: one plane over my station, one about 256 km north
    constexpr const char *kTwo = R"({"time":1800000000,"states":[
 ["4ca1f3","XXA101  ","Ireland",1799999998,1799999999,25.30,54.70,10972.8,false,230.5,271.0,0.0,null,11200.0,"1000",false,0,4],
 ["4ca1f6","XXA104  ","Ireland",1799999998,1799999999,25.30,57.00,10000.0,false,230.5,90.0,0.0,null,10100.0,"1000",false,0,4]
]})";
    test::MockHttpServer server;
    REQUIRE(server.isListening());
    server.set("/token", R"({"access_token":"tok-1","expires_in":1800,"token_type":"Bearer"})");
    server.set("/api/states/all", QByteArray(kTwo));
    const OpenSkyEndpoints ep{.token = server.url(QStringLiteral("token")),
                              .api = server.url(QStringLiteral("api/"))};

    OpenSkyFeed near(QStringLiteral("xx-client"), QStringLiteral("s3cret"), ep, 200.0);
    const auto r = near.poll(kArgs, {});
    REQUIRE(r);
    REQUIRE(r->reports.size() == 1);
    CHECK(r->reports.front().plane.hex == "4CA1F3");

    OpenSkyFeed wide(QStringLiteral("xx-client"), QStringLiteral("s3cret"), ep, 300.0);
    CHECK(wide.poll(kArgs, {})->reports.size() == 2);
    OpenSkyFeed unlimited(QStringLiteral("xx-client"), QStringLiteral("s3cret"), ep);
    CHECK(unlimited.poll(kArgs, {})->reports.size() == 2);
}

TEST_CASE("OpenSky credit estimate", "[feeds][opensky]")
{
    using std::chrono::seconds;
    const auto box = [](double lat_span, double lon_span) {
        return geo::GeoRect{.min_lat_deg = 50.0,
                            .min_lon_deg = 20.0,
                            .max_lat_deg = 50.0 + lat_span,
                            .max_lon_deg = 20.0 + lon_span};
    };
    CHECK(openSkyAreaSqDeg(box(4.0, 6.0)) == Approx(24.0));
    CHECK(openSkyCreditsPerRequest(box(5.0, 5.0)) == 1); // 25: still 1
    CHECK(openSkyCreditsPerRequest(box(5.0, 5.1)) == 2);
    CHECK(openSkyCreditsPerRequest(box(10.0, 10.0)) == 2);
    CHECK(openSkyCreditsPerRequest(box(10.0, 10.1)) == 3);
    CHECK(openSkyCreditsPerRequest(box(20.0, 20.0)) == 3);
    CHECK(openSkyCreditsPerRequest(box(20.0, 21.0)) == 4);
    // across 180°: asked for as all longitudes
    const geo::GeoRect across{
        .min_lat_deg = 60.0, .min_lon_deg = 178.0, .max_lat_deg = 61.0, .max_lon_deg = -178.0};
    CHECK(openSkyAreaSqDeg(across) == Approx(360.0));
    CHECK(openSkyCreditsPerRequest(across) == 3);

    const auto e = openSkyDailyEstimate(box(4.5, 7.4), seconds{120});
    CHECK(e.credits_per_request == 2);
    CHECK(e.requests_per_day == 720);
    CHECK(e.credits_per_day == 1440);
    CHECK_FALSE(e.over_quota);
    CHECK_FALSE(e.near_quota);
    const auto fast = openSkyDailyEstimate(box(9.0, 15.0), seconds{90});
    CHECK(fast.requests_per_day == 960);
    CHECK(fast.credits_per_day == 2880);
    CHECK_FALSE(fast.over_quota);
    const auto big = openSkyDailyEstimate(box(18.0, 30.0), seconds{90});
    CHECK(big.credits_per_day == 3840);
    CHECK_FALSE(big.over_quota);
    CHECK(big.near_quota); // the most 90 s polls can cost
    const auto over = openSkyDailyEstimate(box(18.0, 30.0), seconds{70});
    CHECK(over.over_quota);
    CHECK(over.near_quota);
    CHECK(openSkyDailyEstimate(box(1.0, 1.0), seconds{7}).requests_per_day == 12343); // rounded up
}
