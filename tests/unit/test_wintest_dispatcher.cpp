// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// The WinTestSimulator becomes this harness: frames in, frames out, first
// against a fake handler (byte-exact), then over real UDP on loopback.

#include "jetsked/aircraft/plane_cache.h"
#include "jetsked/core/geo.h"
#include "jetsked/net/wintest/dispatcher.h"
#include "jetsked/net/wintest/server.h"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QNetworkDatagram>
#include <QUdpSocket>

using namespace jetsked;
using namespace jetsked::net;
using namespace jetsked::net::wintest;
using std::chrono::seconds;

namespace {

// 2026-12-13 09:13:27 UTC
constexpr std::chrono::system_clock::time_point kNow{seconds{1'797'153'207}};

struct FakeHandler : Handler {
    std::vector<PathQuery> set_paths;
    std::vector<PathQuery> shown;
    std::vector<std::vector<WatchItem>> replaced, added;
    std::vector<std::optional<std::vector<std::string>>> removed;
    std::vector<NearestEntry> planes{
        {.call = "XXA101", .category = 'M', .qrb_km = 3, .potential = 100, .minutes = 0}};

    Result<std::vector<NearestEntry>> setPath(const PathQuery &q) override
    {
        set_paths.push_back(q);
        return planes;
    }
    void showPath(const PathQuery &q) override { shown.push_back(q); }
    void replaceWatchlist(const std::vector<WatchItem> &i) override { replaced.push_back(i); }
    void addWatch(const std::vector<WatchItem> &i) override { added.push_back(i); }
    void removeWatch(const std::optional<std::vector<std::string>> &c) override { removed.push_back(c); }
};

Message msg(MessageId id, std::string data, std::string dst = "AS")
{
    return Message{.id = id, .src = "WT", .dst = std::move(dst), .data = std::move(data), .extra = {}};
}

QByteArray withChecksum(const char *text, unsigned char ck)
{
    QByteArray b(text);
    b.append(static_cast<char>(ck));
    return b;
}

} // namespace

TEST_CASE("ASSETPATH is answered with a byte-exact ASNEAREST", "[net][wintest]")
{
    FakeHandler h;
    Dispatcher d({}, h);
    const auto in =
        decode(withChecksum(R"(ASSETPATH: "WT" "AS" "1440000,XX1AA,JO50VS,XX2BB,JN59AA"?)", 0x92));
    REQUIRE(in);
    const auto reply = d.handle(in->message, kNow);
    REQUIRE(reply);
    // checksum computed independently, see test_wintest_message.cpp
    CHECK(encode(*reply) ==
          withChecksum(
              R"(ASNEAREST: "AS" "WT" "2026-12-13 09:13:27Z,XX1AA,JO50VS,XX2BB,JN59AA,1,XXA101,M,3,100,0")",
              0xFF));
    REQUIRE(h.set_paths.size() == 1);
    CHECK(h.set_paths[0].band == Band::B144M);
    CHECK(h.set_paths[0].dx.loc == "JN59AA");

    h.planes.clear();
    const auto none = d.handle(in->message, kNow);
    REQUIRE(none);
    CHECK(none->data == "2026-12-13 09:13:27Z,XX1AA,JO50VS,XX2BB,JN59AA,0");
}

TEST_CASE("ASSETPATH requests that upstream dropped get no reply", "[net][wintest]")
{
    FakeHandler h;
    Dispatcher d({}, h);
    CHECK_FALSE(d.handle(msg(MessageId::AsSetPath, "1440000,XX1AA,JO50VS,XX2BB,JN59AA", "OTHER"), kNow));
    CHECK_FALSE(d.handle(msg(MessageId::AsSetPath, "1440000,XX1AA,JO50VS,XX2BB"), kNow));
    CHECK_FALSE(d.handle(msg(MessageId::AsSetPath, "1440000,X,JO50VS,XX2BB,JN59AA"), kNow));
    CHECK_FALSE(d.handle(msg(MessageId::AsSetPath, "1440000,XX1AA,ZZ50VS,XX2BB,JN59AA"), kNow));
    CHECK_FALSE(d.handle(msg(MessageId::AsSetPath, "1000000,XX1AA,JO50VS,XX2BB,JN59AA"), kNow)); // 100 MHz
    CHECK_FALSE(d.handle(msg(MessageId::AsSetPath, "abc,XX1AA,JO50VS,XX2BB,JN59AA"), kNow));
    CHECK(h.set_paths.empty());
}

TEST_CASE("deviation D32: 4-character locators are accepted, long ones cut", "[net][wintest]")
{
    FakeHandler h;
    Dispatcher d({}, h);
    const auto r = d.handle(msg(MessageId::AsSetPath, "4320000,XX1AA,JO50,XX2BB,JN59AA12"), kNow);
    REQUIRE(r);
    CHECK(r->data.starts_with("2026-12-13 09:13:27Z,XX1AA,JO50,XX2BB,JN59AA,"));
    CHECK(h.set_paths.at(0).band == Band::B432M);
}

TEST_CASE("Win-Test frequencies map to bands", "[net][wintest]")
{
    CHECK(bandFromQrg("500000") == Band::B50M);
    CHECK(bandFromQrg("1443000") == Band::B144M); // 144.300 MHz
    CHECK(bandFromQrg("12960000") == Band::B1_2G);
    CHECK(bandFromQrg("103680000") == Band::B10G);
    CHECK(bandFromQrg("760320000") == Band::B76G);
    CHECK(bandFromQrg("0") == Band::None);
    CHECK(bandFromQrg("-1440000") == Band::None);
    CHECK(bandFromQrg("1440000x") == Band::None);
}

TEST_CASE("ASSHOWPATH and the watch list go to the handler", "[net][wintest]")
{
    FakeHandler h;
    Dispatcher d({.server_name = "AS", .watchlist_sync_with_kst = false, .my_call = "XX9ZZ/P"}, h);
    CHECK_FALSE(d.handle(msg(MessageId::AsShowPath, "1440000,XX1AA,JO50VS,XX2BB,JN59AA"), kNow));
    REQUIRE(h.shown.size() == 1);
    CHECK(h.shown[0].my.call == "XX1AA");

    // without sync from KST, ASWATCHLIST is ignored and ASADDWATCH applies
    (void)d.handle(msg(MessageId::AsWatchlist, "1440000,XX3CC,JO60AA"), kNow);
    CHECK(h.replaced.empty());
    (void)d.handle(msg(MessageId::AsAddWatch, "1440000,xx3cc,jo60aa,1,XX4DD,,0,XX9ZZ,JO70AA,1,BAD,JO70AA,1"),
                   kNow);
    REQUIRE(h.added.size() == 1);
    CHECK(h.added[0] == std::vector<WatchItem>{{.call = "XX3CC", .loc = "JO60AA", .checked = true},
                                               {.call = "XX4DD", .loc = "", .checked = false}});
    (void)d.handle(msg(MessageId::AsAddWatch, "1440000,XX3CC,JO60AA"), kNow); // not a multiple of 3
    CHECK(h.added.size() == 1);
    (void)d.handle(msg(MessageId::AsRemoveWatch, "1440000,XX3CC,xx4dd"), kNow);
    (void)d.handle(msg(MessageId::AsRemoveWatch, "1440000"), kNow);
    REQUIRE(h.removed.size() == 2);
    CHECK(h.removed[0] == std::vector<std::string>{"XX3CC", "XX4DD"});
    CHECK_FALSE(h.removed[1]);

    // with sync from KST it is the other way round
    FakeHandler k;
    Dispatcher sync({.server_name = "AS", .watchlist_sync_with_kst = true, .my_call = "XX9ZZ"}, k);
    (void)sync.handle(msg(MessageId::AsWatchlist, "1440000,XX3CC,JO60AA,XX9ZZ,JO70AA,XX4DD,J"), kNow);
    REQUIRE(k.replaced.size() == 1);
    CHECK(k.replaced[0] == std::vector<WatchItem>{{.call = "XX3CC", .loc = "JO60AA", .checked = false}});
    (void)sync.handle(msg(MessageId::AsAddWatch, "1440000,XX3CC,JO60AA,1"), kNow);
    (void)sync.handle(msg(MessageId::AsRemoveWatch, "1440000"), kNow);
    CHECK(k.added.empty());
    CHECK(k.removed.empty());
}

TEST_CASE("the UDP server answers ASSETPATH over loopback", "[net][wintest]")
{
    // flat terrain at 0 m, no databases; one plane over the middle of the path
    const auto planes = std::make_shared<aircraft::PlaneCache>();
    NearestService::Config sc;
    sc.settings.best_case_elevation = false;
    sc.planes = planes;
    NearestService service(sc);
    const PathQuery q{.band = Band::B144M,
                      .my = {.call = "XX1AA", .loc = "JO50VS"},
                      .dx = {.call = "XX2BB", .loc = "JO70VS"}};
    const auto path = service.path(q);
    REQUIRE(path);
    const auto &ends = path->path.endpoints();
    const geo::GeoPoint mid =
        geo::destinationPoint(ends.p1, path->path.bearing12Deg(), path->path.distanceKm() / 2);
    PlaneInfo p;
    p.time = std::chrono::system_clock::now();
    p.hex = "AA0001";
    p.call = "XXA101";
    p.category = PlaneCategory::Heavy;
    p.position = geo::destinationPoint(mid, 0.0, 2.0);
    p.alt_m = 11'000.0;
    p.track_deg = 180.0;
    p.speed_mps = 230.0;
    REQUIRE(planes->insertOrUpdateIfNewer(p));

    QUdpSocket client;
    REQUIRE(client.bind(QHostAddress::LocalHost, 0));
    Server::Config cfg;
    cfg.listen_address = QHostAddress::LocalHost;
    cfg.port = 0;
    cfg.reply_address = QHostAddress::LocalHost;
    cfg.reply_port = client.localPort();
    Server server(cfg, std::move(service));
    REQUIRE(server.start());

    const QByteArray request = encode(msg(MessageId::AsSetPath, "1440000,XX1AA,JO50VS,XX2BB,JO70VS"));
    REQUIRE(client.writeDatagram(request, QHostAddress::LocalHost, server.port()) == request.size());
    const QDeadlineTimer deadline(10'000);
    while (!client.hasPendingDatagrams() && !deadline.hasExpired())
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    REQUIRE(client.hasPendingDatagrams());
    const QNetworkDatagram reply = client.receiveDatagram();
    const auto d = decode(reply.data());
    REQUIRE(d);
    CHECK(d->checksum_ok);
    CHECK(d->message.id == MessageId::AsNearest);
    CHECK(d->message.src == "AS");
    CHECK(d->message.dst == "WT");
    // "<utc>,XX1AA,JO50VS,XX2BB,JO70VS,1,XXA101,H,<qrb>,100,<mins>"
    const std::string &data = d->message.data;
    INFO(data);
    CHECK(data.find(",XX1AA,JO50VS,XX2BB,JO70VS,1,XXA101,H,") != std::string::npos);
    CHECK(data.find(",100,") != std::string::npos);
}
