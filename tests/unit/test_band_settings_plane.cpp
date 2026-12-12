// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/core/band_settings.h"
#include "jetsked/core/plane.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using Catch::Approx;
using jetsked::Band;
using jetsked::PlaneCategory;
namespace pc = jetsked::planecategory;

TEST_CASE("default band settings follow upstream V1.3.0.4", "[core][band]")
{
    using jetsked::defaultBandSetting;
    CHECK(defaultBandSetting(Band::B50M).k_factor == 1.6);
    CHECK(defaultBandSetting(Band::B70M).f1_clearance == 0.1);
    CHECK(defaultBandSetting(Band::B144M).k_factor == 1.5);
    CHECK(defaultBandSetting(Band::B144M).f1_clearance == 0.2);
    CHECK(defaultBandSetting(Band::B432M).k_factor == 1.4);
    CHECK(defaultBandSetting(Band::B432M).f1_clearance == 0.4);
    CHECK(defaultBandSetting(Band::B10G).k_factor == 1.33);
    CHECK(defaultBandSetting(Band::B10G).f1_clearance == 0.6);
    for (const Band b : jetsked::bands::kAll) {
        CHECK(defaultBandSetting(b).max_distance_km == 10.0);
        CHECK(defaultBandSetting(b).ground_clearance_m == 0.0);
    }
    CHECK(defaultBandSetting(Band::None) == jetsked::BandSetting{});
    CHECK(defaultBandSetting(Band::B144M).effectiveRadiusKm() == Approx(6371.0 * 1.5));
}

TEST_CASE("plane categories", "[core][plane]")
{
    CHECK(pc::label(PlaneCategory::Heavy) == "Heavy");
    CHECK(pc::label(PlaneCategory::SuperHeavy) == "Superheavy");
    CHECK(pc::shortLabel(PlaneCategory::Light) == 'L');
    CHECK(pc::shortLabel(PlaneCategory::SuperHeavy) == 'S');
    CHECK(pc::shortLabel(PlaneCategory::None) == 'N');
    CHECK(pc::parseLabel("Medium") == PlaneCategory::Medium);
    CHECK(pc::parseLabel("medium") == PlaneCategory::None); // case-sensitive, as upstream
    CHECK(pc::parseLabel("None") == PlaneCategory::None);
    CHECK(static_cast<int>(PlaneCategory::SuperHeavy) == 4); // stored in databases
}
