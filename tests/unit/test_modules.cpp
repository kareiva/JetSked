// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Every module library links and reports its name; guards the skeleton.

#include "jetsked/adsb/adsb.h"
#include "jetsked/aircraft/aircraft.h"
#include "jetsked/cat/cat.h"
#include "jetsked/core/core.h"
#include "jetsked/elevation/elevation.h"
#include "jetsked/maps/maps.h"
#include "jetsked/net/net.h"
#include "jetsked/planefeeds/planefeeds.h"
#include "jetsked/propagation/propagation.h"
#include "jetsked/signals/signals.h"
#include "jetsked/stations/stations.h"
#include "jetsked/version.h"

#include <catch2/catch_test_macros.hpp>

#include <regex>
#include <string>

TEST_CASE("all modules link", "[skeleton]")
{
    CHECK(jetsked::core::moduleName() == "core");
    CHECK(jetsked::elevation::moduleName() == "elevation");
    CHECK(jetsked::stations::moduleName() == "stations");
    CHECK(jetsked::aircraft::moduleName() == "aircraft");
    CHECK(jetsked::adsb::moduleName() == "adsb");
    CHECK(jetsked::planefeeds::moduleName() == "planefeeds");
    CHECK(jetsked::propagation::moduleName() == "propagation");
    CHECK(jetsked::cat::moduleName() == "cat");
    CHECK(jetsked::net::moduleName() == "net");
    CHECK(jetsked::maps::moduleName() == "maps");
    CHECK(jetsked::signals::moduleName() == "signals");
}

TEST_CASE("version is SemVer", "[skeleton]")
{
    // the project version, whatever it is now: MAJOR.MINOR.PATCH
    static const std::regex kSemVer(R"(\d+\.\d+\.\d+)");
    CHECK(std::regex_match(std::string(jetsked::kVersion), kSemVer));
    CHECK(jetsked::kApplicationId == "io.github.kareiva.JetSked");
}
