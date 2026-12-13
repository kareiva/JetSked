// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
//
// The built-in web server over real HTTP on an ephemeral loopback port.
// The expected JSON shapes come from AirScout/Webserver.cs and the classes
// it serialises; recorded upstream samples are listed in
// docs/golden-requests.md ("Web server JSON shapes").

#include "jetsked/aircraft/aircraft_db.h"
#include "jetsked/aircraft/plane_cache.h"
#include "jetsked/core/geo.h"
#include "jetsked/core/maidenhead.h"
#include "jetsked/net/web/web_server.h"
#include "jetsked/stations/station_db.h"
#include "jetsked/version.h"

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

#include <chrono>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>

using namespace jetsked;
using namespace jetsked::net;

namespace {

struct Fetched {
    int status = 0;
    QByteArray body;
    QByteArray content_type;
    QByteArray cache_control;

    [[nodiscard]] QJsonDocument json() const { return QJsonDocument::fromJson(body); }
};

/// GET \p path_query (starting with '/') from the server on \p port.
Fetched get(quint16 port, const QString &path_query)
{
    QNetworkAccessManager nam;
    nam.setProxy(QNetworkProxy::NoProxy);
    const QNetworkRequest request(QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(port).arg(path_query)));
    std::unique_ptr<QNetworkReply> reply(nam.get(request));
    QEventLoop loop;
    QObject::connect(reply.get(), &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(10000, &loop, &QEventLoop::quit);
    if (!reply->isFinished())
        loop.exec();
    REQUIRE(reply->isFinished());
    return {.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
            .body = reply->readAll(),
            .content_type = reply->rawHeader("Content-Type"),
            .cache_control = reply->rawHeader("Cache-Control")};
}

/// Send \p target verbatim (no client-side normalisation) and return the status code.
int rawStatus(quint16 port, const QByteArray &target)
{
    QTcpSocket s;
    s.connectToHost(QHostAddress::LocalHost, port);
    REQUIRE(s.waitForConnected(5000));
    s.write("GET " + target + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
    QByteArray response;
    QEventLoop loop;
    QObject::connect(&s, &QTcpSocket::readyRead, &loop, [&] {
        response += s.readAll();
        if (response.contains("\r\n\r\n"))
            loop.quit();
    });
    QObject::connect(&s, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    loop.exec();
    // "HTTP/1.1 404 Not Found"
    const QList<QByteArray> words = response.left(response.indexOf("\r\n")).split(' ');
    return words.size() >= 2 ? words.at(1).toInt() : 0;
}

QStringList keys(const QJsonObject &o)
{
    QStringList k = o.keys();
    k.sort();
    return k;
}

QStringList sorted(QStringList l)
{
    l.sort();
    return l;
}

/// A JetSked data directory, a wwwroot and a server on an ephemeral port.
struct Fixture {
    QTemporaryDir dir;
    std::shared_ptr<aircraft::PlaneCache> planes = std::make_shared<aircraft::PlaneCache>();
    std::unique_ptr<WebServer> server;
    quint16 port = 0;

    explicit Fixture(const std::function<void(WebServer::Config &)> &tweak = {})
    {
        REQUIRE(dir.isValid());
        REQUIRE(QDir(dir.path()).mkpath(QStringLiteral("www/sub")));
        write(QStringLiteral("www/index.html"), "<html>jetsked</html>");
        write(QStringLiteral("www/sub/app.js"), "var x = 1;");
        write(QStringLiteral("secret.txt"), "top secret");
        std::filesystem::create_symlink("../secret.txt", path("www/link.txt"));

        WebServer::Config c;
        c.service.settings.web_address = QStringLiteral("127.0.0.1");
        c.service.settings.web_port = 0;
        c.service.settings.best_case_elevation = false; // flat terrain, no search
        c.service.data_dir = dir.path();
        c.service.planes = planes;
        c.wwwroot = path("www");
        if (tweak)
            tweak(c);
        server = std::make_unique<WebServer>(std::move(c));
        const auto p = server->start();
        REQUIRE(p);
        port = *p;
        REQUIRE(port != 0);
    }

    [[nodiscard]] std::filesystem::path path(const char *rel) const
    {
        return std::filesystem::path(dir.path().toStdString()) / rel;
    }
    void write(const QString &rel, const QByteArray &data) const
    {
        QFile f(dir.filePath(rel));
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(data);
    }
    [[nodiscard]] Fetched fetch(const QString &path_query) const { return get(port, path_query); }
};

QStringList locationKeys()
{
    return sorted(
        {"Call", "Loc", "Lat", "Lon", "Source", "Hits", "Elevation", "BestCaseElevation", "LastUpdated"});
}
QStringList qrvKeys()
{
    return sorted({"Call", "Loc", "Band", "AntennaHeight", "AntennaGain", "Power", "LastUpdated"});
}

} // namespace

TEST_CASE("web server: static files, 404 and no path traversal", "[net][web]")
{
    const Fixture f;
    CHECK(f.server->isListening());
    CHECK(f.server->port() == f.port);

    const auto root = f.fetch(QStringLiteral("/"));
    CHECK(root.status == 200);
    CHECK(root.body == "<html>jetsked</html>");
    CHECK(root.content_type.startsWith("text/html"));
    CHECK(root.cache_control == "no-cache");

    const auto js = f.fetch(QStringLiteral("/sub/app.js?v=1"));
    CHECK(js.status == 200);
    CHECK(js.body == "var x = 1;");
    CHECK(js.content_type.contains("javascript"));

    const auto missing = f.fetch(QStringLiteral("/nothing.html"));
    CHECK(missing.status == 404);
    CHECK(missing.body == "Not found!");

    // never outside wwwroot
    CHECK(rawStatus(f.port, "/../secret.txt") == 404);
    CHECK(rawStatus(f.port, "/%2e%2e/secret.txt") == 404);
    CHECK(rawStatus(f.port, "/sub/..%2f..%2fsecret.txt") == 404);
    CHECK(rawStatus(f.port, "/sub/%5c..%5csecret.txt") == 404);
    CHECK(rawStatus(f.port, "/link.txt") == 404); // symlink out of wwwroot
    CHECK(rawStatus(f.port, "/sub") == 404);      // a directory

    f.server->stop();
    CHECK_FALSE(f.server->isListening());
    CHECK(f.server->port() == 0);
}

TEST_CASE("web server: bind address", "[net][web]")
{
    WebServer::Config c;
    c.service.settings.web_address = QStringLiteral("not an address");
    c.service.settings.web_port = 0;
    WebServer s(c);
    CHECK_FALSE(s.start());
    CHECK(Settings{}.web_address == u"127.0.0.1"); // D4: loopback by default
}

TEST_CASE("web server: version, bands, bandvalues, aircraftcategories", "[net][web]")
{
    const Fixture f;
    const auto version = f.fetch(QStringLiteral("/version.json"));
    CHECK(version.content_type == "text/json");
    CHECK(version.body == QByteArray("\"") + QByteArray(kVersion.data(), kVersion.size()) + "\"");

    const auto bands = f.fetch(QStringLiteral("/bands.json")).json().array();
    REQUIRE(bands.size() == 12);
    CHECK(bands.first().toString() == u"50M");
    CHECK(bands.at(4).toString() == u"1.2G");

    // upper case path: upstream compared case-insensitively
    const auto values = f.fetch(QStringLiteral("/BANDVALUES.JSON")).json().array();
    REQUIRE(values.size() == 12);
    CHECK(keys(values.at(2).toObject()) == QStringList{"Name", "Value"});
    CHECK(values.at(2).toObject().value(u"Name").toString() == u"144M");
    CHECK(values.at(2).toObject().value(u"Value").toInt() == 144);

    const auto cats = f.fetch(QStringLiteral("/aircraftcategories.json")).json().array();
    REQUIRE(cats.size() == 5);
    CHECK(cats.at(0).toObject().value(u"Name").toString() == u"None");
    CHECK(cats.at(4).toObject().value(u"Name").toString() == u"Superheavy");
    CHECK(cats.at(4).toObject().value(u"Value").toInt() == 4);
}

TEST_CASE("web server: settings and plane feed settings blank secrets (D6)", "[net][web]")
{
    const Fixture f([](WebServer::Config &c) {
        c.service.settings.server_name = QStringLiteral("JS");
        c.plane_feeds = [] {
            return std::vector<WebPlaneFeed>{
                {QStringLiteral("OpenSky"),
                 QJsonObject{{"ClientID", "me"},
                             {"ClientSecret", "s3cr3t"},
                             {"Timeout", 30},
                             {"URL", "https://user:pw@example.org/api?apikey=K3Y&box=1"}}},
                {QStringLiteral("Local readsb"), QJsonObject{{"url", "http://127.0.0.1:8080/"}}},
            };
        };
    });
    const auto settings = f.fetch(QStringLiteral("/settings.json"));
    CHECK(settings.content_type == "text/json");
    const QJsonObject s = settings.json().object();
    CHECK(s.size() == 242); // every upstream setting
    CHECK(s.value(u"Server_Name").toString() == u"JS");
    CHECK(s.value(u"Webserver_Port").toInt() == 0);
    CHECK(s.value(u"Path_BestCaseElevation").toBool() == false);
    CHECK(s.value(u"Band").toInt() == 144);
    CHECK(s.value(u"MyCall").toString().isEmpty());
    CHECK(s.value(u"AirScout_Instance_ID").toString().isEmpty());
    CHECK(s.value(u"Planes_PlaneFeed1").toString() == u"OpenSky");
    CHECK(s.value(u"Planes_PlaneFeed3").toString() == u"[none]");
    const QJsonArray rows = s.value(u"Path_Band_Settings").toArray();
    REQUIRE(rows.size() == 12);
    CHECK(keys(rows.at(2).toObject()) == sorted({"BAND", "K-FACTOR", "F1-CLEARANCE", "GROUNDCLEARANCE",
                                                 "MAXDISTANCE", "MAXSQUINT", "MAXELEVATION"}));
    CHECK(rows.at(2).toObject().value(u"BAND").toString() == u"144M");
    const QJsonArray maps = s.value(u"Map_Providers").toArray();
    REQUIRE(maps.size() == 2);
    CHECK(maps.at(0).toObject().value(u"Name").toString() == u"OpenStreetMap");
    CHECK(maps.at(0).toObject().value(u"APIKey").isNull());
    CHECK_FALSE(settings.body.contains("airscout.eu"));

    const auto feeds = f.fetch(QStringLiteral("/planefeedsettings.json")).json().array();
    REQUIRE(feeds.size() == 2);
    const QJsonObject first = feeds.at(0).toObject();
    CHECK(keys(first) == QStringList{"Name", "Value"});
    CHECK(first.value(u"Name").toString() == u"OpenSky");
    const QJsonObject v = first.value(u"Value").toObject();
    CHECK(keys(v) == QStringList{"ClientID", "ClientSecret", "Timeout", "URL"});
    CHECK(v.value(u"ClientID").toString().isEmpty());
    CHECK(v.value(u"ClientSecret").toString().isEmpty());
    CHECK(v.value(u"Timeout").toInt() == 30);
    CHECK(v.value(u"URL").toString() == u"https://example.org/api?apikey&box=1");
    CHECK(feeds.at(1).toObject().value(u"Value").toObject().value(u"url").toString() ==
          u"http://127.0.0.1:8080/");
}

TEST_CASE("web server: location and qrv", "[net][web]")
{
    const Fixture f;
    {
        auto db = stations::StationDatabase::open(stations::StationDatabase::defaultFile(f.dir.path()));
        REQUIRE(db);
        const auto l =
            stations::locationFromLoc("XX1AA", "JO50VS", stations::Timestamp{std::chrono::seconds{0}});
        REQUIRE(l);
        REQUIRE(db->put(*l));
        stations::Qrv q = stations::defaultQrv("XX1AA", "JO50VS", Band::B432M);
        q.antenna_height_m = 25;
        REQUIRE(db->putQrv(q));
    }

    // keys and values in any case
    const auto one = f.fetch(QStringLiteral("/location.json?Call=xx1aa&bestcaseelevation=false"));
    CHECK(one.content_type == "text/json");
    const QJsonObject l = one.json().object();
    CHECK(keys(l) == locationKeys());
    CHECK(l.value(u"Call").toString() == u"XX1AA");
    CHECK(l.value(u"Loc").toString() == u"JO50VS");
    CHECK(l.value(u"Source").toInt() == 1); // FROMLOC
    CHECK(l.value(u"LastUpdated").toString() == u"1970-01-01T00:00:00Z");

    const auto all = f.fetch(QStringLiteral("/location.json?call=XX1AA&loc=all")).json().array();
    REQUIRE(all.size() == 1);
    CHECK(keys(all.at(0).toObject()) == locationKeys());

    // a locator not in the database: its centre
    const QJsonObject other = f.fetch(QStringLiteral("/location.json?call=XX9ZZ&loc=JN59")).json().object();
    CHECK(other.value(u"Loc").toString() == u"JN59");
    // D40: unknown and no locator → null
    CHECK(f.fetch(QStringLiteral("/location.json?call=XX9ZZ")).body == "null");
    CHECK(f.fetch(QStringLiteral("/location.json?call=X")).body == "Error: X is not a valid callsign!");
    CHECK(f.fetch(QStringLiteral("/location.json?call=XX1AA&bestcaseelevation=maybe"))
              .body.startsWith("Error:"));

    const QJsonObject q =
        f.fetch(QStringLiteral("/qrv.json?call=XX1AA&loc=JO50VS&band=432M")).json().object();
    CHECK(keys(q) == qrvKeys());
    CHECK(q.value(u"Band").toInt() == 432);
    CHECK(q.value(u"AntennaHeight").toDouble() == 25.0);
    const auto qall = f.fetch(QStringLiteral("/qrv.json?call=XX1AA&loc=JO50VS&band=ALL")).json().array();
    CHECK(qall.size() == 1);
    CHECK(f.fetch(QStringLiteral("/qrv.json?call=XX1AA&loc=JO50VS&band=144M")).body ==
          "Error: QRV info not found in database!");
    CHECK(f.fetch(QStringLiteral("/qrv.json?call=XX1AA&loc=JO50VS&band=7M")).body ==
          "Error: 7M is not a valid band value!");
}

TEST_CASE("web server: elevation and propagation paths", "[net][web]")
{
    const Fixture f;
    const QStringList epath_keys =
        sorted({"Bearing12", "Bearing21", "Distance", "Lat1", "Lon1", "Lat2", "Lon2", "StepWidth", "Count",
                "Path", "Valid", "Selected", "Location1", "Location2", "QRV1", "QRV2", "LastUpdated"});
    const QJsonObject e =
        f.fetch(QStringLiteral(
                    "/elevationpath.json?mycall=XX1AA&mylat=50.77&mylon=11.79&dxcall=XX2BB&dxloc=JN59"))
            .json()
            .object();
    CHECK(keys(e) == epath_keys);
    CHECK(e.value(u"Location1").isNull()); // position given as lat/lon
    CHECK(keys(e.value(u"Location2").toObject()) == locationKeys());
    CHECK(keys(e.value(u"QRV1").toObject()) == qrvKeys());
    CHECK(e.value(u"QRV1").toObject().value(u"Band").toInt() == 144); // default band
    CHECK(e.value(u"Path").toArray().size() == e.value(u"Count").toInt());
    CHECK(e.value(u"StepWidth").toDouble() == 90.0); // glo90
    CHECK(f.fetch(QStringLiteral("/elevationpath.json?mycall=XX1AA&mylat=95&mylon=1&dxcall=XX2BB&dxloc=JN59"))
              .body == "Error: 95 is not a valid latitude!");
    CHECK(f.fetch(QStringLiteral("/elevationpath.json?mycall=XX1AA&dxcall=XX2BB&dxloc=JN59")).body ==
          "Error: MyLocation not found in database!");

    const QJsonObject p =
        f.fetch(QStringLiteral(
                    "/propagationpath.json?mycall=XX1AA&myloc=JO50VS&dxcall=XX2BB&dxloc=JN59&band=432M"))
            .json()
            .object();
    CHECK(keys(p) == sorted({"Bearing12",
                             "Bearing21",
                             "Distance",
                             "Lat1",
                             "Lon1",
                             "h1",
                             "Lat2",
                             "Lon2",
                             "h2",
                             "QRG",
                             "Radius",
                             "F1_Clearance",
                             "StepWidth",
                             "Eps1_Min",
                             "Eps2_Min",
                             "Valid",
                             "Selected",
                             "LocalObstructed",
                             "LocalObstruction",
                             "Location1",
                             "Location2",
                             "QRV1",
                             "QRV2",
                             "LastUpdated"}));
    CHECK(p.value(u"QRG").toDouble() == 0.432); // GHz
    CHECK(p.value(u"Valid").toBool());
    CHECK(p.value(u"LocalObstruction").toDouble() == -std::numeric_limits<double>::max());
    CHECK(p.value(u"Location1").toObject().value(u"Loc").toString() == u"JO50VS");
    CHECK(p.value(u"QRV2").toObject().value(u"Band").toInt() == 432);
    CHECK(p.value(u"h1").toDouble() == 10.0); // flat terrain + default antenna
}

TEST_CASE("web server: planes, AircraftList and nearestplanes", "[net][web]")
{
    const Fixture f;
    const auto my = maidenhead::toLatLon("JO50VS").value();
    const auto dx = maidenhead::toLatLon("JN59").value();
    PlaneInfo plane;
    plane.time = std::chrono::system_clock::now();
    plane.hex = "3C6444";
    plane.call = "DLH4AB";
    plane.reg = "D-AIBA";
    plane.type = "A319";
    plane.position = geo::midPoint(my, dx);
    plane.alt_m = 11'000;
    plane.track_deg = geo::bearingDeg(my, dx) + 90.0;
    plane.speed_mps = 230;
    plane.category = PlaneCategory::Medium;
    f.planes->insertOrUpdateIfNewer(plane);

    const auto planes = f.fetch(QStringLiteral("/planes.json"));
    CHECK(planes.content_type == "text/json");
    const QJsonObject po = planes.json().object();
    CHECK(po.value(u"full_count").toInt() == 1);
    const QJsonArray row = po.value(u"00000000").toArray();
    REQUIRE(row.size() == 18);
    CHECK(row.at(0).toString() == u"3C6444");
    CHECK(row.at(4).toDouble() == 36089.0); // ft
    CHECK(row.at(16).toString() == u"DLH4AB");

    const QJsonObject vrs = f.fetch(QStringLiteral("/AircraftList.json")).json().object();
    CHECK(vrs.value(u"totalAc").toInt() == 1);
    const QJsonObject ac = vrs.value(u"acList").toArray().at(0).toObject();
    CHECK(ac.value(u"Icao").toString() == u"3C6444");
    CHECK(ac.value(u"WTC").toInt() == 2);

    const auto near = f.fetch(
        QStringLiteral("/nearestplanes.json?mycall=XX1AA&myloc=JO50VS&dxcall=XX2BB&dxloc=JN59&band=144M"));
    const QJsonArray list = near.json().array();
    REQUIRE(list.size() == 1);
    const QJsonObject n = list.at(0).toObject();
    CHECK(
        keys(n) ==
        sorted({"Time",           "Call",      "Reg",     "Hex",       "Lat",      "Lon",          "Alt",
                "Alt_m",          "Track",     "Speed",   "Speed_kmh", "Type",     "Manufacturer", "Model",
                "Category",       "From",      "To",      "VSpeed",    "IntPoint", "IntQRB",       "AltDiff",
                "Potential",      "Eps1",      "Eps2",    "Theta1",    "Theta2",   "Angle",        "Squint",
                "SignalStrength", "Ambiguous", "Comment", "OldTime",   "OldLat",   "OldLon",       "OldAlt",
                "OldTrack",       "OldSpeed"}));
    CHECK(n.value(u"Hex").toString() == u"3C6444");
    CHECK(n.value(u"Category").toInt() == 2);
    CHECK(n.value(u"Potential").toInt() == 100);
    CHECK(keys(n.value(u"IntPoint").toObject()) == QStringList{"Lat", "Lon"});
    CHECK(n.value(u"Time").toString().endsWith(u'Z'));
    CHECK(f.fetch(QStringLiteral(
                      "/nearestplanes.json?mycall=XX1AA&myloc=JO50VS&dxcall=XX2BB&dxloc=JN59&band=all"))
              .body == "Error: ALL is not a valid band value!");
}

TEST_CASE("web server: airports", "[net][web]")
{
    SECTION("from aircraft.db3")
    {
        const Fixture f;
        {
            auto db = aircraft::AircraftDatabase::open(aircraft::AircraftDatabase::defaultFile(f.dir.path()));
            REQUIRE(db);
            REQUIRE(db->putAirport({.icao = "EYVI",
                                    .iata = "VNO",
                                    .position = {.lat_deg = 54.6341, .lon_deg = 25.2858},
                                    .alt_m = 197,
                                    .name = "Vilnius",
                                    .country = "LT",
                                    .last_updated = stations::Timestamp{std::chrono::seconds{86400}}}));
        }
        const QJsonArray a = f.fetch(QStringLiteral("/airports.json")).json().array();
        REQUIRE(a.size() == 1);
        const QJsonObject o = a.at(0).toObject();
        CHECK(keys(o) == sorted({"ICAO", "IATA", "Lat", "Lon", "Alt", "Airport", "Country", "LastUpdated"}));
        CHECK(o.value(u"Airport").toString() == u"Vilnius");
        CHECK(o.value(u"LastUpdated").toString() == u"1970-01-02T00:00:00Z");
    }
    SECTION("from the callback")
    {
        const Fixture f(
            [](WebServer::Config &c) { c.airports = [] { return std::vector<aircraft::Airport>(2); }; });
        CHECK(f.fetch(QStringLiteral("/airports.json")).json().array().size() == 2);
    }
}

TEST_CASE("web server: the shipped web UI is complete", "[net][web]")
{
    const auto wwwroot =
        std::filesystem::path(JETSKED_TEST_DATA_DIR) / ".." / ".." / "share" / "jetsked" / "wwwroot";
    REQUIRE(std::filesystem::is_directory(wwwroot));
    const Fixture f([&](WebServer::Config &c) { c.wwwroot = wwwroot; });
    CHECK(f.fetch(QStringLiteral("/")).body.contains("dist/index.html"));
    const auto page = f.fetch(QStringLiteral("/dist/index.html"));
    REQUIRE(page.status == 200);
    CHECK(f.fetch(QStringLiteral("/LICENSES/README.txt")).status == 200);

    // every local script, stylesheet and icon sprite the page loads is there
    const QString html = QString::fromUtf8(page.body);
    static const QRegularExpression ref(QStringLiteral(R"re((?:src|href)="([^"#]*)[^"]*")re"));
    int checked = 0;
    for (auto it = ref.globalMatch(html); it.hasNext();) {
        const QString target = it.next().captured(1);
        if (target.isEmpty() || target == u"./" || target.contains(u':')) // anchors, links, javascript:
            continue;
        const QString path =
            target.startsWith(u'/') ? QDir::cleanPath(target) : QStringLiteral("/dist/%1").arg(target);
        INFO(path.toStdString());
        CHECK(f.fetch(path).status == 200);
        ++checked;
    }
    CHECK(checked > 20);
    for (const char *icon :
         {"/resources/icons/aircrafts/magenta.svg", "/resources/icons/markers/red-dot.svg",
          "/resources/icons/markers/blue_small.svg", "/resources/icons/markers/airport.svg"})
        CHECK(f.fetch(QString::fromLatin1(icon)).status == 200);
}
