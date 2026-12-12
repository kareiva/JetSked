// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Port tests for ScoutBase.Core/Callsign.cs. The callsigns are invented or
// use the XX test prefix, apart from shape examples from upstream's comments.

#include "jetsked/core/callsign.h"

#include <catch2/catch_test_macros.hpp>

namespace cs = jetsked::callsign;

TEST_CASE("valid callsign shapes", "[core][callsign]")
{
    for (const char *ok : {"9A5O", "DL0GTH", "G7RAU", "T91CO", "XX0AAA", "xx9zzz", "  XX0AAA ", "M0A",
                           "2E0XYZ", "DL/XX0AAA/P", "XX0AAA/MM", "PA/XX0AAA", "XX0AAA/P"}) {
        INFO(ok);
        CHECK(cs::isValid(ok));
    }
}

TEST_CASE("invalid callsigns", "[core][callsign]")
{
    for (const char *bad : {"", "  ", "X", "XX", "XX-0AAA", "XX0 AAA", "/XX0AAA", "XX0AAA/", "A/B/C/D",
                            "ABCDEF", "99A", "9AA", "X00", "ÄX0AAA"}) {
        INFO(bad);
        CHECK_FALSE(cs::isValid(bad));
    }
}

TEST_CASE("cutting prefixes and suffixes", "[core][callsign]")
{
    CHECK(cs::cut("XX0AAA") == "XX0AAA");
    CHECK(cs::cut("DL/XX0AAA/P") == "XX0AAA");
    CHECK(cs::cut("XX0AAA/MM") == "XX0AAA");
    CHECK(cs::cut("PA/XX0AAA") == "XX0AAA");
    CHECK(cs::cut("XX0AAA/QRP") == "XX0AAA");
    CHECK(cs::cut("xx0aaa/p") == "xx0aaa"); // case kept, as upstream
    // A long part after the slash is the call itself.
    CHECK(cs::cut("XX0AAA/LONGER") == "LONGER");
}

TEST_CASE("deviation D14: Cut no longer returns an empty string", "[core][callsign][deviation]")
{
    // Upstream threw internally on these and returned "".
    CHECK(cs::cut("DL/AB") == "DL");
    CHECK(cs::cut("AB/P") == "AB");
}
