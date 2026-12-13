// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Byte-exact Win-Test frames. The checksums were computed independently
// (Python: (sum(bytes) & 0xFF) | 0x80) from the format in WinTest/WinTest.cs.

#include "jetsked/net/wintest/message.h"

#include <catch2/catch_test_macros.hpp>

using namespace jetsked::net::wintest;

namespace {

QByteArray bytes(const char *text, unsigned char ck)
{
    QByteArray b(text);
    b.append(static_cast<char>(ck));
    return b;
}

} // namespace

TEST_CASE("message names go on the wire as text", "[net][wintest]")
{
    CHECK(name(MessageId::AsSetPath) == "ASSETPATH");
    CHECK(messageId("ASNEAREST") == MessageId::AsNearest);
    CHECK(messageId("asnearest") == MessageId::Unknown); // case-sensitive, as Enum.Parse
    CHECK(messageId("252") == MessageId::Unknown);
}

TEST_CASE("frames are encoded byte for byte", "[net][wintest]")
{
    const Message setpath{.id = MessageId::AsSetPath,
                          .src = "WT",
                          .dst = "AS",
                          .data = "1440000,XX1AA,JO50VS,XX2BB,JN59AA",
                          .extra = {}};
    CHECK(encode(setpath) == bytes(R"(ASSETPATH: "WT" "AS" "1440000,XX1AA,JO50VS,XX2BB,JN59AA"?)", 0x92));

    // ASNEAREST has a single placeholder: no '?' before the checksum
    const Message nearest{.id = MessageId::AsNearest,
                          .src = "AS",
                          .dst = "WT",
                          .data = "2026-12-13 09:13:27Z,XX1AA,JO50VS,XX2BB,JN59AA,1,XXA101,M,3,100,0",
                          .extra = {}};
    CHECK(encode(nearest) ==
          bytes(R"(ASNEAREST: "AS" "WT" "2026-12-13 09:13:27Z,XX1AA,JO50VS,XX2BB,JN59AA,1,XXA101,M,3,100,0")",
                0xFF));

    CHECK(encode(Message{.id = MessageId::None, .src = "A", .dst = "B", .data = "C", .extra = {}}).isEmpty());
    CHECK(encode(Message{.id = MessageId::Unknown, .src = "A", .dst = "B", .data = "C", .extra = {}})
              .isEmpty());
}

TEST_CASE("frames decode back", "[net][wintest]")
{
    const auto d = decode(bytes(R"(ASSETPATH: "WT" "AS" "1440000,XX1AA,JO50VS,XX2BB,JN59AA"?)", 0x92));
    REQUIRE(d);
    CHECK(d->checksum_ok);
    CHECK(d->message.id == MessageId::AsSetPath);
    CHECK(d->message.src == "WT");
    CHECK(d->message.dst == "AS");
    CHECK(d->message.data == "1440000,XX1AA,JO50VS,XX2BB,JN59AA");
    CHECK(d->message.extra.empty());

    const Message az = winTestTracking("AS", 123.4)[0];
    const auto back = decode(encode(az));
    REQUIRE(back);
    CHECK(back->message == az);
    CHECK(back->checksum_ok);

    // a wrong checksum is reported but the frame still decodes (upstream
    // never checked it)
    auto bad = encode(az);
    bad[bad.size() - 1] = '\x80';
    REQUIRE(decode(bad));
    CHECK_FALSE(decode(bad)->checksum_ok);

    // no checksum at all: upstream dropped the closing quote instead
    const auto bare = decode(QByteArray(R"(ASSETPATH: "WT" "AS" "1440000,XX1AA,JO50VS,XX2BB,JN59AA")"));
    REQUIRE(bare);
    CHECK(bare->message.data == "1440000,XX1AA,JO50VS,XX2BB,JN59AA");
}

TEST_CASE("malformed frames are rejected, not thrown on (D32)", "[net][wintest]")
{
    for (const char *f :
         {"", "X", "ASSETPATH", R"(ASSETPATH:"WT" "AS")", R"(ASSETPATH: "WT")", R"(ASSETPATH: "WT" "AS")"})
        CHECK_FALSE(decode(QByteArray(f)));
    const auto unknown = decode(bytes(R"(FOO: "A" "B" "C"?)", 0x00));
    REQUIRE(unknown);
    CHECK(unknown->message.id == MessageId::Unknown);
}

TEST_CASE("fields cannot break the framing", "[net][wintest]")
{
    const Message m{.id = MessageId::Status, .src = "W\"T", .dst = "A\xC3\xA4S", .data = "x", .extra = {}};
    const QByteArray f = encode(m);
    CHECK(f.startsWith(R"(STATUS: "WT" "A??S" "x"?)"));
}

TEST_CASE("rotator frames", "[net][wintest]")
{
    CHECK(encode(winTestTracking("AS", 123.4)[0]) == bytes(R"(SETAZIMUTH: "AS" "" "AUTO" 00 123?)", 0xB6));
    const auto as = airScoutTracking("AS", 123.456789, 4.5);
    REQUIRE(as.size() == 3);
    CHECK(as[0].id == MessageId::SetAzimuth);
    CHECK(as[1].id == MessageId::SetElevation);
    CHECK(as[1].extra == " 00 005"); // 4.5 rounds away from zero
    CHECK(encode(as[2]) == bytes(R"(SETAZEL: "AS" "" "AUTO" 00 123.45678900 4.50000000?)", 0x9C));
}

TEST_CASE(".NET's \"000\" format", "[net][wintest]")
{
    CHECK(format000(0.0) == "000");
    CHECK(format000(7.5) == "008");
    CHECK(format000(359.6) == "360");
    CHECK(format000(-0.4) == "000");
    CHECK(format000(-5.0) == "-005");
    CHECK(format000(1234.0) == "1234");
}
