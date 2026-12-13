// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Fake data only: N0000X-style registrations, XX-prefixed codes, made-up hexes.

#include "jetsked/aircraft/aircraft_db.h"
#include "jetsked/aircraft/tar1090_db.h"

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QTemporaryDir>

#include <array>
#include <stop_token>
#include <vector>
#include <zlib.h>

#include "mock_http_server.h"

using namespace jetsked::aircraft;
using jetsked::PlaneCategory;
using jetsked::PlaneInfo;
using jetsked::test::MockHttpServer;
using std::chrono::seconds;

namespace {

constexpr Timestamp kT0{seconds{1'800'000'000}};
constexpr Timestamp kT1{seconds{1'800'000'600}};

struct TempDb {
    const QTemporaryDir dir;
    AircraftDatabase db = AircraftDatabase::open(dir.filePath(QStringLiteral("aircraft.db3"))).value();
};

QByteArray gzip(const QByteArray &data)
{
    z_stream zs{};
    REQUIRE(deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) ==
            Z_OK);
    QByteArray out(static_cast<qsizetype>(deflateBound(&zs, static_cast<uLong>(data.size()))) + 32, '\0');
    zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.constData())); // NOLINT
    zs.avail_in = static_cast<uInt>(data.size());
    zs.next_out = reinterpret_cast<Bytef *>(out.data()); // NOLINT
    zs.avail_out = static_cast<uInt>(out.size());
    REQUIRE(deflate(&zs, Z_FINISH) == Z_STREAM_END);
    out.resize(static_cast<qsizetype>(zs.total_out));
    deflateEnd(&zs);
    return out;
}

constexpr qint64 kMiB = qint64{1024} * 1024;

QByteArray fakeCsv()
{
    return QByteArrayLiteral("A00001;N0000X;XX20;00;FAKE TYPE;2001;\n"
                             "a00002;N0001X;XX30;10;FAKE TYPE 2;;\n"
                             "not-a-hex;N0002X;XX20;;;;\n"
                             "\n"
                             "A00003;;;;;;\n");
}

} // namespace

TEST_CASE("an empty aircraft database opens and finds nothing", "[aircraft][db]")
{
    const TempDb t;
    CHECK(t.db.aircraftCount().value() == 0);
    CHECK(t.db.typeCount().value() == 0);
    CHECK(t.db.airlineCount().value() == 0);
    CHECK(t.db.airportCount().value() == 0);
    CHECK_FALSE(t.db.aircraftByHex("A00001").value());
    CHECK_FALSE(t.db.typeByIcao("XX20").value());
    CHECK_FALSE(t.db.airlineForCallsign("XXA123").value());
    CHECK_FALSE(t.db.airportByIcao("XXAA").value());
    CHECK_FALSE(t.db.registrationPrefix("N0000X").value());

    PlaneInfo p;
    p.hex = "A00001";
    REQUIRE(t.db.enrich(p));
    CHECK(p.reg.empty());

    // Reopening keeps the schema version.
    const QString file = t.dir.filePath(QStringLiteral("aircraft.db3"));
    auto again = AircraftDatabase::open(file);
    REQUIRE(again);
    CHECK(again->aircraftCount().value() == 0);
}

TEST_CASE("aircraft lookups by hex, registration and call", "[aircraft][db]")
{
    TempDb t;
    REQUIRE(t.db.putAircraft(
        {.hex = " a00001", .call = "xxa123", .reg = "n0000x", .type_code = "xx20", .last_updated = kT0}));
    const auto a = t.db.aircraftByHex("A00001").value();
    REQUIRE(a);
    CHECK(*a ==
          AircraftEntry{
              .hex = "A00001", .call = "XXA123", .reg = "N0000X", .type_code = "XX20", .last_updated = kT0});
    CHECK(t.db.aircraftByHex("a00001").value() == a);
    CHECK(t.db.aircraftByReg("N0000X").value() == a);
    CHECK(t.db.aircraftByCall(" xxa123 ").value() == a);
    CHECK_FALSE(t.db.aircraftByReg("").value());
    CHECK_FALSE(
        t.db.putAircraft({.hex = "XYZ", .call = {}, .reg = {}, .type_code = {}, .last_updated = kT0}));
    // A quote in the key is data, not SQL (upstream concatenated it; D30).
    CHECK_FALSE(t.db.aircraftByReg("N' OR '1'='1").value());
}

TEST_CASE("type designators carry the wake category", "[aircraft][db]")
{
    TempDb t;
    REQUIRE(t.db.putType({.icao = "XX20",
                          .iata = "",
                          .manufacturer = "FAKE",
                          .model = "Twenty",
                          .category = PlaneCategory::Medium,
                          .last_updated = kT0}));
    REQUIRE(t.db.putType({.icao = "XX20",
                          .iata = "X2",
                          .manufacturer = "FAKE",
                          .model = "Twenty (newer)",
                          .category = PlaneCategory::Heavy,
                          .last_updated = kT1}));
    const auto ty = t.db.typeByIcao("xx20").value();
    REQUIRE(ty);
    CHECK(ty->model == "Twenty (newer)"); // the most recent row wins, as upstream
    CHECK(ty->category == PlaneCategory::Heavy);
    CHECK(t.db.typeByIata("X2").value() == ty);
    CHECK(t.db.typeCount().value() == 2);
}

TEST_CASE("enrich fills only what the feed left empty", "[aircraft][db]")
{
    TempDb t;
    REQUIRE(t.db.putAircraft(
        {.hex = "A00001", .call = "XXA1", .reg = "N0000X", .type_code = "XX20", .last_updated = kT0}));
    REQUIRE(t.db.putType({.icao = "XX20",
                          .iata = "",
                          .manufacturer = "FAKE",
                          .model = "Twenty",
                          .category = PlaneCategory::Light,
                          .last_updated = kT0}));
    PlaneInfo p;
    p.hex = "a00001";
    p.call = "XXB2";
    REQUIRE(t.db.enrich(p));
    CHECK(p.call == "XXB2");
    CHECK(p.reg == "N0000X");
    CHECK(p.type == "XX20");
    CHECK(p.manufacturer == "FAKE");
    CHECK(p.model == "Twenty");
    CHECK(p.category == PlaneCategory::Light);

    PlaneInfo q;
    q.hex = "A00009";
    q.type = "XX20";
    q.model = "Reported";
    REQUIRE(t.db.enrich(q));
    CHECK(q.model == "Reported");
    CHECK(q.manufacturer == "FAKE");
}

TEST_CASE("airports by ICAO and IATA code", "[aircraft][db]")
{
    TempDb t;
    REQUIRE(t.db.putAirport({.icao = "XXAA",
                             .iata = "XQA",
                             .position = {.lat_deg = 54.5, .lon_deg = 25.25},
                             .alt_m = 197.5,
                             .name = "Fake Field",
                             .country = "XX",
                             .last_updated = kT0}));
    REQUIRE(t.db.putAirport({.icao = "",
                             .iata = "XQB",
                             .position = {.lat_deg = 1.0, .lon_deg = 2.0},
                             .alt_m = 0.0,
                             .name = "No ICAO",
                             .country = "XX",
                             .last_updated = kT0}));
    const auto ap = t.db.airportByIcao("xxaa").value();
    REQUIRE(ap);
    CHECK(ap->position.lat_deg == 54.5);
    CHECK(ap->position.lon_deg == 25.25);
    CHECK(ap->alt_m == 197.5);
    CHECK(ap->name == "Fake Field");
    CHECK(t.db.airportByIata("XQA").value() == ap);
    CHECK(t.db.airportByIata("XQB").value()->name == "No ICAO");
    CHECK_FALSE(t.db.airportByIcao("").value()); // an empty code never matches
    CHECK_FALSE(t.db.putAirport({.icao = "XXBB",
                                 .iata = "",
                                 .position = {.lat_deg = 91.0, .lon_deg = 0.0},
                                 .alt_m = 0.0,
                                 .name = {},
                                 .country = {},
                                 .last_updated = kT0}));
}

TEST_CASE("airlines come from the main database or the attached airlines file", "[aircraft][db]")
{
    const QTemporaryDir dir;
    const QString airlines = dir.filePath(QStringLiteral("airlines.db3"));
    {
        auto ol = AircraftDatabase::open(airlines).value();
        REQUIRE(ol.putAirline(
            {.icao = "XXA", .iata = "X1", .name = "Fake Air", .country = "Nowhere", .last_updated = kT0}));
    }
    auto db = AircraftDatabase::open(dir.filePath(QStringLiteral("aircraft.db3")), airlines).value();
    CHECK(db.airlineCount().value() == 1);
    const auto a = db.airlineForCallsign("xxa123").value();
    REQUIRE(a);
    CHECK(a->name == "Fake Air");
    CHECK(db.airlineByIata("X1").value() == a);
    CHECK_FALSE(db.airlineForCallsign("X1234").value());

    // The main database's own row is preferred.
    REQUIRE(db.putAirline(
        {.icao = "XXA", .iata = "X1", .name = "Local Override", .country = "Nowhere", .last_updated = kT0}));
    CHECK(db.airlineByIcao("XXA").value()->name == "Local Override");

    // A missing airlines file is no error.
    auto none = AircraftDatabase::open(dir.filePath(QStringLiteral("b.db3")),
                                       dir.filePath(QStringLiteral("missing.db3")));
    REQUIRE(none);
    CHECK(none->airlineCount().value() == 0);
    CHECK_FALSE(QFile::exists(dir.filePath(QStringLiteral("missing.db3"))));
}

TEST_CASE("callsign to airline designator", "[aircraft][db]")
{
    CHECK(airlineDesignator(" xxa123 ") == "XXA");
    CHECK(airlineDesignator("XXA") == "XXA");
    CHECK(airlineDesignator("XX1234").empty());
    CHECK(airlineDesignator("XX").empty());
}

TEST_CASE("registration prefix lookup (deviation D30)", "[aircraft][db]")
{
    using V = std::vector<std::string>;
    CHECK(registrationPrefixCandidates("xx-abc") == V{"XX-", "XX", "X"});
    CHECK(registrationPrefixCandidates("X-ABCD") == V{"X-", "X"});
    CHECK(registrationPrefixCandidates("N0000X") == V{"N-", "N"}); // treated as N-0000X
    // Upstream crashed on these (reg[1] of "N"; Substring(0, -1) without a '-').
    CHECK(registrationPrefixCandidates("N").empty());
    CHECK(registrationPrefixCandidates("XXABC").empty());
    CHECK(registrationPrefixCandidates("NXABC").empty());
    CHECK(registrationPrefixCandidates("-ABC").empty());
    CHECK(registrationPrefixCandidates("").empty());

    TempDb t;
    REQUIRE(t.db.putRegistrationPrefix(
        {.prefix = "XX", .country = "Fakeland", .remarks = {}, .last_updated = kT0}));
    REQUIRE(t.db.putRegistrationPrefix(
        {.prefix = "N", .country = "Fake States", .remarks = {}, .last_updated = kT0}));
    CHECK(t.db.registrationPrefix("XX-ABC").value()->country == "Fakeland");
    CHECK(t.db.registrationPrefix("N0000X").value()->country == "Fake States");
    CHECK_FALSE(t.db.registrationPrefix("XY-ABC").value());
}

TEST_CASE("mergeAircraft updates only with newer rows and keeps known fields", "[aircraft][db]")
{
    TempDb t;
    REQUIRE(t.db.putAircraft(
        {.hex = "A00001", .call = "XXA1", .reg = "N0000X", .type_code = "XX20", .last_updated = kT0}));
    const std::vector<AircraftEntry> rows{
        {.hex = "A00001", .call = "", .reg = "", .type_code = "XX30", .last_updated = kT1},
        {.hex = "A00002", .call = "", .reg = "N0001X", .type_code = "", .last_updated = kT1},
        {.hex = "bad", .call = "", .reg = "", .type_code = "", .last_updated = kT1},
    };
    CHECK(t.db.mergeAircraft(rows).value() == 2);
    const auto a = t.db.aircraftByHex("A00001").value();
    REQUIRE(a);
    CHECK(a->call == "XXA1");
    CHECK(a->reg == "N0000X");
    CHECK(a->type_code == "XX30");
    CHECK(a->last_updated == kT1);

    const std::vector<AircraftEntry> older{
        {.hex = "A00001", .call = "", .reg = "N9999X", .type_code = "", .last_updated = kT0}};
    CHECK(t.db.mergeAircraft(older).value() == 0);
    CHECK(t.db.aircraftByHex("A00001").value()->reg == "N0000X");
}

TEST_CASE("tar1090-db CSV and gzip", "[aircraft][tar1090]")
{
    const auto gz = gzip(fakeCsv());
    const auto csv = gunzip(gz, kMiB);
    REQUIRE(csv);
    CHECK(*csv == fakeCsv());
    CHECK_FALSE(gunzip(gz, 10));                       // larger than allowed
    CHECK_FALSE(gunzip(gz.left(gz.size() / 2), kMiB)); // truncated
    CHECK_FALSE(gunzip("plain text", kMiB));

    const Tar1090Rows rows = parseTar1090Csv(*csv, kT0);
    REQUIRE(rows.rows.size() == 3);
    CHECK(rows.skipped == 1);
    CHECK(rows.rows[0] ==
          AircraftEntry{
              .hex = "A00001", .call = "", .reg = "N0000X", .type_code = "XX20", .last_updated = kT0});
    CHECK(rows.rows[1].hex == "A00002");
    CHECK(rows.rows[2].reg.empty());
}

TEST_CASE("tar1090-db download from a mock server", "[aircraft][tar1090]")
{
    MockHttpServer http;
    REQUIRE(http.isListening());
    http.set("/csv/aircraft.csv.gz", gzip(fakeCsv()));
    http.set("/csv/broken.csv.gz", QByteArray("not gzip"));

    const QTemporaryDir dir;
    auto db = AircraftDatabase::open(dir.filePath(QStringLiteral("aircraft.db3"))).value();
    const QString target = dir.filePath(QStringLiteral("tar1090-db"));

    SECTION("success imports and saves the file with attribution")
    {
        const Tar1090Db t(http.url(QStringLiteral("csv/aircraft.csv.gz")), target);
        const auto r = t.fetch(db);
        REQUIRE(r);
        CHECK(r->parsed == 3);
        CHECK(r->skipped == 1);
        CHECK(r->imported == 3);
        CHECK(db.aircraftByHex("A00002").value()->reg == "N0001X");
        CHECK(QFile::exists(t.localFile()));
        CHECK(QFile::exists(target + QStringLiteral("/ATTRIBUTION.txt")));
        REQUIRE(http.requests().size() == 1);
        CHECK(http.requests().front().headers.value("user-agent").startsWith("JetSked/"));

        // The saved file can be imported again without the network.
        const auto again = t.importLocal(db);
        REQUIRE(again);
        CHECK(again->parsed == 3);
        CHECK(http.requests().size() == 1);
    }
    SECTION("HTTP errors and bad files fail without saving")
    {
        const Tar1090Db missing(http.url(QStringLiteral("csv/nothing.gz")), target);
        CHECK_FALSE(missing.fetch(db));
        const Tar1090Db broken(http.url(QStringLiteral("csv/broken.csv.gz")), target);
        CHECK_FALSE(broken.fetch(db));
        CHECK_FALSE(QFile::exists(broken.localFile()));
        CHECK(db.aircraftCount().value() == 0);
        CHECK_FALSE(broken.importLocal(db));
    }
    SECTION("plain http is refused for remote hosts")
    {
        const Tar1090Db remote(QUrl(QStringLiteral("http://example.org/aircraft.csv.gz")), target);
        const auto r = remote.fetch(db);
        REQUIRE_FALSE(r);
        CHECK(r.error().message.contains(QStringLiteral("https")));
        CHECK(http.requests().empty());
    }
    SECTION("a stop request cancels")
    {
        const std::stop_source stop;
        stop.request_stop();
        const Tar1090Db t(http.url(QStringLiteral("csv/aircraft.csv.gz")), target);
        CHECK_FALSE(t.fetch(db, stop.get_token()));
        CHECK(db.aircraftCount().value() == 0);
    }
    CHECK(tar1090DbDefaultUrl().scheme() == QStringLiteral("https"));
    CHECK(tar1090DbAttribution().contains(QStringLiteral("Mictronics")));
}
