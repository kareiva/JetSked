// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/aircraft/plane_checker.h"

#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace jetsked;
using namespace jetsked::aircraft;

namespace {

PlaneInfo good()
{
    PlaneInfo p;
    p.time = std::chrono::system_clock::time_point{std::chrono::seconds{1'800'000'000}};
    p.hex = "AA0001";
    p.call = "XXA101";
    p.position = {.lat_deg = 50.0, .lon_deg = 11.0};
    p.alt_m = 10'000.0;
    p.track_deg = 90.0;
    p.speed_mps = 230.0;
    return p;
}

} // namespace

TEST_CASE("hex addresses", "[aircraft][checker]")
{
    CHECK(normalizedHex(" aa00ff ") == "AA00FF");
    CHECK(normalizedHex("\"AA00FF\"") == "AA00FF");
    CHECK_FALSE(normalizedHex("AA00F"));
    CHECK_FALSE(normalizedHex("AA00FG"));
    CHECK_FALSE(normalizedHex("~AA00F"));
    CHECK_FALSE(normalizedHex(""));
}

TEST_CASE("callsigns need no airline (D9)", "[aircraft][checker]")
{
    CHECK(normalizedCall("xxa101 ") == "XXA101");
    CHECK(normalizedCall("N123AB") == "N123AB"); // private, not an airline
    CHECK(normalizedCall("") == "");             // no callsign: kept, shown by hex
    CHECK_FALSE(normalizedCall("XX1"));
    CHECK_FALSE(normalizedCall("XX-101"));
    CHECK_FALSE(normalizedCall("[unknown]"));
    CHECK_FALSE(normalizedCall("XXA1012345"));
}

TEST_CASE("plane reports are checked for plausibility", "[aircraft][checker]")
{
    CHECK(check(good()) == Rejection::None);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const auto with = [](auto change) {
        PlaneInfo p = good();
        change(p);
        return check(p);
    };
    CHECK(with([](PlaneInfo &p) { p.hex = "XYZ"; }) == Rejection::Hex);
    CHECK(with([](PlaneInfo &p) { p.call = "X-1"; }) == Rejection::Call);
    CHECK(with([](PlaneInfo &p) { p.time = {}; }) == Rejection::Time);
    // NaN passed upstream's comparisons
    CHECK(with([&](PlaneInfo &p) { p.position.lat_deg = nan; }) == Rejection::Position);
    CHECK(with([](PlaneInfo &p) { p.position.lon_deg = 181.0; }) == Rejection::Position);
    CHECK(with([&](PlaneInfo &p) { p.alt_m = nan; }) == Rejection::Altitude);
    CHECK(with([](PlaneInfo &p) { p.alt_m = -1.0; }) == Rejection::Altitude);
    CHECK(with([](PlaneInfo &p) { p.alt_m = 31'000.0; }) == Rejection::Altitude);
    CHECK(with([](PlaneInfo &p) { p.track_deg = 360.5; }) == Rejection::Track);
    CHECK(with([](PlaneInfo &p) { p.speed_mps = std::numeric_limits<double>::infinity(); }) ==
          Rejection::Speed);
    CHECK(with([](PlaneInfo &p) { p.speed_mps = -1.0; }) == Rejection::Speed);
}
