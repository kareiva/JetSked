// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/aircraft/plane_cache.h"
#include "jetsked/planefeeds/feed_runner.h"
#include "jetsked/planefeeds/http_get.h"
#include "jetsked/planefeeds/readsb_feed.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QFile>

#include <algorithm>
#include <filesystem>

#include "mock_http_server.h"

using namespace jetsked;
using namespace jetsked::planefeeds;
using Catch::Approx;
using std::chrono::seconds;
using std::chrono::system_clock;

namespace {

QByteArray fixture(const char *name)
{
    QFile f(QString::fromStdString((std::filesystem::path(JETSKED_TEST_DATA_DIR) / "feeds" / name).string()));
    REQUIRE(f.open(QIODevice::ReadOnly));
    return f.readAll();
}

const PlaneReport *byHex(const std::vector<PlaneReport> &v, const std::string &hex)
{
    const auto it = std::ranges::find_if(v, [&](const PlaneReport &r) { return r.plane.hex == hex; });
    return it == v.end() ? nullptr : &*it;
}

constexpr system_clock::time_point kNow{seconds{1'800'000'000}};

} // namespace

TEST_CASE("readsb aircraft.json is converted to SI", "[feeds][readsb]")
{
    const auto r = parseAircraftJson(fixture("readsb_aircraft.json"), {});
    REQUIRE(r);
    // ~aa0003 (TIS-B), aa0005 (no position), aa0006 (position 120 s old) are skipped
    CHECK(r->size() == 4);
    const PlaneReport *a = byHex(*r, "AA0001");
    REQUIRE(a);
    CHECK(a->plane.call == "XXA101");
    CHECK(a->plane.reg == "N0001X");
    CHECK(a->plane.type == "A320");
    CHECK(a->plane.alt_m == Approx(36000 * 0.3048));
    CHECK(a->plane.speed_mps == Approx(450.0 * 1852.0 / 3600.0));
    CHECK(a->plane.track_deg == 90.0);
    CHECK(a->plane.vspeed_mps.value() == Approx(-64 * 0.3048 / 60.0));
    CHECK(a->plane.category == PlaneCategory::Medium);
    CHECK(a->plane.time == kNow - seconds{2}); // now − seen_pos
    CHECK_FALSE(a->on_ground);
    CHECK(byHex(*r, "AA0002")->on_ground);
    CHECK(byHex(*r, "AA0004")->plane.category == PlaneCategory::Heavy);
    CHECK(byHex(*r, "AA0004")->plane.call.empty());

    CHECK_FALSE(parseAircraftJson("not json", kNow));
    CHECK_FALSE(parseAircraftJson(R"({"now": 1})", kNow));
}

TEST_CASE("old dump1090 aircraft.json", "[feeds][readsb]")
{
    const auto r = parseAircraftJson(fixture("dump1090_aircraft.json"), {});
    REQUIRE(r);
    CHECK(r->size() == 2);
    const PlaneReport *a = byHex(*r, "BB0001");
    REQUIRE(a);
    CHECK(a->plane.alt_m == Approx(35000 * 0.3048));
    CHECK(a->plane.speed_mps == Approx(440 * 1852.0 / 3600.0));
    CHECK(a->plane.vspeed_mps.value() == 0.0);
    CHECK(byHex(*r, "BB0002")->on_ground);
}

TEST_CASE("adsb.lol v2 records parse the same way", "[feeds][readsb]")
{
    const auto r = parseAircraftJson(fixture("adsblol/point_frankfurt_25nm.json"), {}, seconds{60});
    REQUIRE(r);
    const auto airborne = std::ranges::count_if(*r, [](const PlaneReport &p) { return !p.on_ground; });
    CHECK(airborne == 7);
    // "now" is in milliseconds there
    const auto t = std::chrono::duration_cast<seconds>(r->front().plane.time.time_since_epoch()).count();
    CHECK(t > 1'790'000'000);
    CHECK(t < 1'800'000'000);
}

TEST_CASE("only valid airborne reports reach the cache", "[feeds]")
{
    const auto r = parseAircraftJson(fixture("readsb_aircraft.json"), {});
    REQUIRE(r);
    const FeedArgs args{.area = {}, .my = {}, .min_alt_m = 0.0, .max_alt_m = 15'000.0};
    const auto planes = acceptReports(*r, args);
    // AA0002 is on the ground; AA0007's callsign "X" is implausible
    REQUIRE(planes.size() == 2);
    CHECK(planes[0].hex == "AA0001");
    CHECK(planes[1].hex == "AA0004");
    FeedArgs high = args;
    high.min_alt_m = 5000.0;
    CHECK(acceptReports(*r, high).size() == 1);
}

TEST_CASE("the receiver URL is resolved to aircraft.json", "[feeds][readsb]")
{
    CHECK(ReadsbFeed::aircraftJsonUrl(QUrl(QStringLiteral("http://rx.example/dump1090"))).toString() ==
          QStringLiteral("http://rx.example/dump1090/data/aircraft.json"));
    CHECK(ReadsbFeed::aircraftJsonUrl(QUrl(QStringLiteral("http://rx.example:8080/"))).toString() ==
          QStringLiteral("http://rx.example:8080/data/aircraft.json"));
    CHECK(ReadsbFeed::aircraftJsonUrl(QUrl(QStringLiteral("http://rx.example/x/aircraft.json"))).toString() ==
          QStringLiteral("http://rx.example/x/aircraft.json"));
}

TEST_CASE("the feed polls over HTTP with an honest User-Agent", "[feeds][readsb][http]")
{
    test::MockHttpServer server;
    REQUIRE(server.isListening());
    server.set("/dump1090/data/aircraft.json", fixture("readsb_aircraft.json"));
    aircraft::PlaneCache cache;
    FeedRunner runner(std::make_unique<ReadsbFeed>(server.url(QStringLiteral("dump1090"))), cache);
    const FeedArgs args{.area = {}, .my = {}, .min_alt_m = 0.0, .max_alt_m = 15'000.0};
    const FeedStatus s = runner.pollOnce(args);
    CHECK(s.error.isEmpty());
    CHECK(s.received == 4);
    CHECK(s.accepted == 2);
    CHECK(s.updated == 2);
    CHECK(cache.size() == 2);
    REQUIRE(server.requests().size() == 1);
    const QByteArray ua = server.requests().front().headers.value("user-agent");
    CHECK(ua.startsWith("Qt/"));
    CHECK_FALSE(ua.contains("Mozilla"));
    CHECK_FALSE(server.requests().front().headers.contains("referer"));
    // the same document again: nothing newer
    CHECK(runner.pollOnce(args).updated == 0);
}

TEST_CASE("429 and Retry-After slow the feed down", "[feeds][http]")
{
    test::MockHttpServer server;
    server.set("/data/aircraft.json",
               test::MockHttpServer::Response{429, "slow down", {{"Retry-After", "120"}}});
    aircraft::PlaneCache cache;
    FeedRunner runner(std::make_unique<ReadsbFeed>(server.url()), cache);
    const FeedStatus s = runner.pollOnce({});
    CHECK(s.error.isEmpty());
    CHECK(s.next_poll == seconds{120});

    server.set("/data/aircraft.json", test::MockHttpServer::Response{500, "oops", {}});
    CHECK_FALSE(runner.pollOnce({}).error.isEmpty());

    const auto now = system_clock::time_point{seconds{1'445'412'480}}; // 2015-10-21 07:28:00
    CHECK(parseRetryAfter("30", now) == seconds{30});
    CHECK(parseRetryAfter("Wed, 21 Oct 2015 07:30:00 GMT", now) == seconds{120});
    CHECK_FALSE(parseRetryAfter("soon", now));
    CHECK_FALSE(parseRetryAfter("-5", now));
}

namespace {

class TermsFeed final : public IPlaneFeed {
public:
    [[nodiscard]] QString name() const override { return QStringLiteral("terms"); }
    [[nodiscard]] QString version() const override { return QStringLiteral("1"); }
    [[nodiscard]] QString info() const override { return {}; }
    [[nodiscard]] QString disclaimer() const override
    {
        return QStringLiteral("You must accept these terms.");
    }
    [[nodiscard]] bool hasSettings() const override { return false; }
    [[nodiscard]] QJsonObject settings() const override { return {}; }
    void setSettings(const QJsonObject &) override {}
    [[nodiscard]] std::chrono::seconds minimumInterval() const override { return seconds{300}; }
    Result<PollResult> poll(const FeedArgs &, const std::stop_token &) override { return PollResult{}; }
};

} // namespace

TEST_CASE("a feed with terms does not start until they are accepted", "[feeds]")
{
    aircraft::PlaneCache cache;
    FeedRunner runner(std::make_unique<TermsFeed>(), cache);
    CHECK_FALSE(runner.start({}, seconds{1}, false));
    REQUIRE(runner.start({}, seconds{1}, true));
    runner.stop();
}
