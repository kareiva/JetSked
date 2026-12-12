// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/core/units.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <numbers>

using namespace jetsked::units;
using namespace jetsked::units::literals;
using Catch::Approx;

TEST_CASE("length conversions", "[core][units]")
{
    CHECK(toMeters(1000_ft).value() == Approx(304.8));
    CHECK(toFeet(304.8_m).value() == Approx(1000.0));
    CHECK(toKilometers(1500_m).value() == Approx(1.5));
    CHECK(toMeters(2.5_km).value() == Approx(2500.0));
}

TEST_CASE("speed conversions", "[core][units]")
{
    CHECK(toMetersPerSecond(100_kt).value() == Approx(51.4444).epsilon(1e-5));
    CHECK(toKnots(toMetersPerSecond(450_kt)).value() == Approx(450.0));
    CHECK(toMetersPerSecond(KilometersPerHour{36.0}).value() == Approx(10.0));
}

TEST_CASE("angle conversions", "[core][units]")
{
    CHECK(toRadians(180_deg).value() == Approx(std::numbers::pi));
    CHECK(toDegrees(Radians{std::numbers::pi / 2}).value() == Approx(90.0));
}

TEST_CASE("quantity arithmetic stays in its unit", "[core][units]")
{
    Meters h = 100_m;
    h += 50_m;
    CHECK(h.value() == 150.0);
    CHECK((h - 25_m).value() == 125.0);
    CHECK((2.0 * h).value() == 300.0);
    CHECK(h / 50_m == 3.0);
    CHECK(10_m < 20_m);
    // Meters + Feet does not compile: there is no mixed-unit operator.
}
