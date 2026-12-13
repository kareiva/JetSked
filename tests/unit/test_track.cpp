// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Hand-derived values for TrackCalculator; upstream golden values are
// requested in docs/golden-requests.md (G8).

#include "jetsked/core/geo.h"
#include "jetsked/core/propagation_math.h"
#include "jetsked/core/track.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <numbers>

using namespace jetsked;
using Catch::Approx;

namespace {
constexpr double kR = 6371.0 * 4.0 / 3.0; // effective radius, k = 4/3
}

TEST_CASE("track: look at a plane due north", "[core][track]")
{
    const track::Station st{.position = {.lat_deg = 0.0, .lon_deg = 0.0}, .height_asl_m = 100.0};
    // 1° of latitude north along the meridian
    const geo::GeoPoint plane{.lat_deg = 1.0, .lon_deg = 0.0};
    const double d_km = geo::kEarthRadiusKm * std::numbers::pi / 180.0;
    const auto l = track::look(st, plane, 10'000.0, kR);
    CHECK(l.azimuth_deg == Approx(0.0).margin(1e-9));
    CHECK(l.distance_km == Approx(d_km).epsilon(1e-12));
    // law of cosines over the effective earth
    const double a = d_km / kR;
    const double r1 = kR + 0.1;
    const double r2 = kR + 10.0;
    const double slant = std::sqrt(r1 * r1 + r2 * r2 - 2.0 * r1 * r2 * std::cos(a));
    CHECK(l.slant_range_km == Approx(slant).epsilon(1e-12));
    // elevation: the angle between the local horizontal at the station and the line to the plane
    const double eps = std::asin((r2 * std::cos(a) - r1) / slant);
    CHECK(l.elevation_deg == Approx(eps * 180.0 / std::numbers::pi).epsilon(1e-9));
}

TEST_CASE("track: closing speed of a plane flying straight at the station", "[core][track]")
{
    // on the ground, both ends at 0 m: slant = 2R·sin(d/(2R)) with R the effective radius
    // and d measured on the plain earth, so d(slant)/dt = v · (R_e/R)·… see below
    const track::Station st{.position = {.lat_deg = 0.0, .lon_deg = 0.0}, .height_asl_m = 0.0};
    const track::Target t{.position = {.lat_deg = 1.0, .lon_deg = 0.0},
                          .alt_m = 0.0,
                          .track_deg = 180.0,
                          .speed_mps = 250.0,
                          .vspeed_mps = std::nullopt};
    const double d_km = geo::kEarthRadiusKm * std::numbers::pi / 180.0;
    // slant(d) = 2·kR·sin(d / (2·kR)) ⇒ d slant / d d = cos(d / (2·kR))
    const double expected = 250.0 * std::cos(d_km / (2.0 * kR));
    CHECK(track::closingSpeedMps(st, t, kR) == Approx(expected).epsilon(1e-6));

    // flying away: negative
    track::Target away = t;
    away.track_deg = 0.0;
    CHECK(track::closingSpeedMps(st, away, kR) == Approx(-expected).epsilon(1e-6));

    // tangential at the vertex of its great circle: no closing speed
    track::Target across = t;
    across.track_deg = 90.0;
    CHECK(track::closingSpeedMps(st, across, kR) == Approx(0.0).margin(1e-6));
}

TEST_CASE("track: a climb overhead changes the slant range at the climb rate", "[core][track]")
{
    const track::Station st{.position = {.lat_deg = 50.0, .lon_deg = 10.0}, .height_asl_m = 0.0};
    const track::Target t{
        .position = st.position, .alt_m = 5'000.0, .track_deg = 0.0, .speed_mps = 0.0, .vspeed_mps = 10.0};
    CHECK(track::closingSpeedMps(st, t, kR) ==
          Approx(-10.0).epsilon(1e-6)); // cancellation in the law of cosines
}

TEST_CASE("track: Doppler shift and upstream's finite difference", "[core][track]")
{
    // f·v/(c+v), up to the cancellation in upstream's f − f·c/(c+v)
    CHECK(track::dopplerShiftHz(144e6, 250.0) == Approx(144e6 * 250.0 / (3e8 + 250.0)).epsilon(1e-8));
    CHECK(track::dopplerShiftHz(144e6, 250.0) > 0.0);
    CHECK(track::dopplerShiftHz(144e6, -250.0) < 0.0);
    // (old − new)·1000/dt
    CHECK(track::closingSpeedFromSlantRanges(100.0, 99.5, 2.0) == Approx(250.0));
    CHECK(track::closingSpeedFromSlantRanges(100.0, 99.5, 0.0) == 0.0);
    CHECK(track::closingSpeedFromSlantRanges(100.0, 99.5, -1.0) == 0.0);
}

TEST_CASE("track: values for both stations", "[core][track]")
{
    const track::Station my{.position = {.lat_deg = 50.0, .lon_deg = 10.0}, .height_asl_m = 300.0};
    const track::Station dx{.position = {.lat_deg = 50.0, .lon_deg = 16.0}, .height_asl_m = 200.0};
    const track::Target t{.position = {.lat_deg = 50.2, .lon_deg = 13.0},
                          .alt_m = 11'000.0,
                          .track_deg = 90.0,
                          .speed_mps = 230.0,
                          .vspeed_mps = 0.0};
    const auto v = track::compute(my, dx, t, 432e6, kR);
    CHECK(v.my.azimuth_deg == Approx(geo::bearingDeg(my.position, t.position)));
    CHECK(v.dx.azimuth_deg == Approx(geo::bearingDeg(dx.position, t.position)));
    // flying east: away from my station, towards the DX station
    CHECK(v.my_closing_mps < 0.0);
    CHECK(v.dx_closing_mps > 0.0);
    CHECK(v.my_doppler_hz == Approx(track::dopplerShiftHz(432e6, v.my_closing_mps)));
    CHECK(v.my.elevation_deg > 0.0);
    CHECK(track::isRotatorReady(v.my));
}

TEST_CASE("track: single shot towards the DX station", "[core][track]")
{
    const geo::GeoPoint my{.lat_deg = 50.0, .lon_deg = 10.0};
    const geo::GeoPoint dx{.lat_deg = 52.0, .lon_deg = 1.0};
    const auto l = track::pointAtStation(my, dx);
    CHECK(l.azimuth_deg == Approx(geo::bearingDeg(my, dx)));
    CHECK(l.elevation_deg == 0.0);
    CHECK(track::isRotatorReady(l));
    CHECK_FALSE(track::isRotatorReady({.azimuth_deg = 360.0}));
    CHECK_FALSE(track::isRotatorReady({.azimuth_deg = -1.0}));
    CHECK_FALSE(track::isRotatorReady({.azimuth_deg = std::numeric_limits<double>::quiet_NaN()}));
}
