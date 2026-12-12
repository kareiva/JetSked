// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Hand-derived checks for the Propagation.cs port. Golden values from
// upstream (docs/golden-requests.md, G1) will be added on top of these.

#include "jetsked/core/propagation_math.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

using Catch::Approx;
namespace prop = jetsked::propagation;

namespace {
constexpr double kR = 6371.0 * 4.0 / 3.0; // k = 4/3
constexpr double kHalfPi = std::numbers::pi / 2;
} // namespace

TEST_CASE("straight up: elevation and theta are 90 degrees", "[core][propagation]")
{
    CHECK(prop::slantRangeFromHeights(10, 0, 10010, kR) == Approx(10.0));
    CHECK(prop::epsilonFromHeights(10, 0, 10010, kR) == Approx(kHalfPi));
    CHECK(prop::thetaFromHeights(10, 0, 10010, kR) == Approx(kHalfPi));
}

TEST_CASE("height above the horizontal grows as d^2/2R", "[core][propagation]")
{
    // Zero elevation from the ground: H ~= d^2 / (2R) for d << R.
    const double H_m = prop::heightFromEpsilon(0, 100, 0, kR);
    CHECK(H_m == Approx(100.0 * 100.0 / (2 * kR) * 1000).epsilon(1e-3));
    CHECK(prop::heightFromEpsilon(0, 0, 0, kR) == Approx(0.0).margin(1e-6));
    // A higher horizon angle means a higher minimum height.
    CHECK(prop::heightFromEpsilon(0, 100, 0.01, kR) > H_m);
}

TEST_CASE("height and elevation are inverse", "[core][propagation]")
{
    for (const double h : {0.0, 10.0, 150.0}) {
        for (const double d : {1.0, 50.0, 300.0, 600.0}) {
            for (const double eps : {-0.005, 0.0, 0.001, 0.01}) {
                const double H = prop::heightFromEpsilon(h, d, eps, kR);
                INFO("h=" << h << " d=" << d << " eps=" << eps << " H=" << H);
                CHECK(prop::epsilonFromHeights(h, d, H, kR) == Approx(eps).margin(1e-9));
                // distanceFromEpsilon returns the far solution of the asin; it
                // inverts heightFromEpsilon only when the object is clearly above
                // the observer (near H ~= h the inversion is ill-conditioned).
                if (H > h + 1.0)
                    CHECK(prop::distanceFromEpsilon(h, H, eps, kR) == Approx(d).epsilon(1e-6));
            }
        }
    }
}

TEST_CASE("Fresnel zone radius", "[core][propagation]")
{
    // 144 MHz, mid-path of 500 km: sqrt(300/0.144 * 125) m.
    CHECK(prop::f1RadiusM(0.144, 250, 250) == Approx(std::sqrt(300.0 / 0.144 * 125.0)));
    CHECK(prop::f1RadiusM(0.144, 250, 250) == Approx(510.3).margin(0.1));
    CHECK(prop::f1RadiusM(10.368, 0, 500) == 0.0);
    CHECK(prop::f1RadiusM(0.432, 100, 400) == Approx(prop::f1RadiusM(0.432, 400, 100)));
}

TEST_CASE("radio horizon", "[core][propagation]")
{
    CHECK(prop::visibilityDistanceKm(0, 10000, 6371) == Approx(std::sqrt(2 * 6371.0) * std::sqrt(10.0)));
    CHECK(prop::visibilityDistanceKm(0, 0, kR) == 0.0);
    CHECK(prop::alphaFromDistance(kR, kR) == 1.0);
}

TEST_CASE("Doppler shift", "[core][propagation]")
{
    CHECK(prop::dopplerShiftHz(144e6, 0) == 0.0);
    // Close to f·v/c for v << c; positive when moving away.
    CHECK(prop::dopplerShiftHz(144e6, 300) == Approx(144.0).epsilon(1e-5));
    CHECK(prop::dopplerShiftHz(144e6, -300) == Approx(-144.0).epsilon(1e-5));
}
