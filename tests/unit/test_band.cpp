// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/core/band.h"

#include <catch2/catch_test_macros.hpp>

using jetsked::Band;
namespace bands = jetsked::bands;

TEST_CASE("band labels and names", "[core][band]")
{
    CHECK(bands::label(Band::B144M) == "144M");
    CHECK(bands::label(Band::B1_2G) == "1.2G");
    CHECK(bands::label(Band::None) == "None");
    CHECK(bands::enumName(Band::B1_2G) == "B1_2G");
    CHECK(bands::enumName(Band::All) == "BALL");

    CHECK(bands::parseLabel("144m") == Band::B144M);
    CHECK(bands::parseLabel(" all ") == Band::All);
    CHECK(bands::parseLabel("1.2G") == Band::B1_2G);
    CHECK(bands::parseLabel("2m") == Band::None); // unknown text: None, as upstream
    CHECK(bands::parseEnumName("B10G") == Band::B10G);
    CHECK_FALSE(bands::parseEnumName("b10g").has_value());
}

TEST_CASE("band frequencies", "[core][band]")
{
    CHECK(bands::toMHz(Band::B432M) == 432.0);
    CHECK(bands::toHz(Band::B144M) == 144e6);
    CHECK(bands::toGHz(Band::B10G) == 10.368);
}

TEST_CASE("next and previous band", "[core][band]")
{
    CHECK(bands::next(Band::B144M) == Band::B432M);
    CHECK(bands::next(Band::B76G) == Band::B76G); // clamped
    CHECK(bands::previous(Band::B144M) == Band::B70M);
    CHECK(bands::previous(Band::B50M) == Band::B50M); // clamped
    // Upstream quirk kept: a non-band starts from the first entry.
    CHECK(bands::next(Band::None) == Band::B70M);
    CHECK(bands::previous(Band::None) == Band::B50M);
}
