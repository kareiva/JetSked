// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/core/band_settings.h"

#include <algorithm>

namespace jetsked {

// port of AirScout.Core/BandSettings.cs:GenerateDefault, with the
// Path_Default_* values from AirScout.Core/Properties/Settings.settings
BandSetting defaultBandSetting(Band band) noexcept
{
    if (std::ranges::find(bands::kAll, band) == bands::kAll.end())
        return BandSetting{};

    BandSetting s{
        .k_factor = 1.33,          // Path_Default_K_Factor
        .f1_clearance = 0.6,       // Path_Default_F1_Clearance
        .ground_clearance_m = 0.0, // Path_Default_Ground_Clearance
        .max_distance_km = 10.0,   // Path_Default_Max_Distance
        .max_squint = 0.0,         // Path_Default_Max_Squint
        .max_elevation = 0.0,      // Path_Default_Max_Elevation
    };
    switch (band) {
    case Band::B50M:
    case Band::B70M:
        s.k_factor = 1.6;
        s.f1_clearance = 0.1;
        break;
    case Band::B144M:
        s.k_factor = 1.5;
        s.f1_clearance = 0.2;
        break;
    case Band::B432M:
        s.k_factor = 1.4;
        s.f1_clearance = 0.4;
        break;
    default: break;
    }
    return s;
}

} // namespace jetsked
