// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Per-band path settings. Port of AirScout.Core/BandSettings.cs.

#include "jetsked/core/band.h"
#include "jetsked/core/geo.h"

#include <limits>

namespace jetsked {

struct BandSetting {
    /// Effective earth radius factor (k). The radius used by the propagation
    /// maths is geo::kEarthRadiusKm × k.
    double k_factor = 1.33;
    /// Required clearance as a fraction of the first Fresnel zone radius.
    double f1_clearance = 0.6;
    double ground_clearance_m = 0.0;
    /// A plane counts as "near the path" up to this distance [km].
    double max_distance_km = 10.0;
    /// Stored but not used anywhere upstream; kept for settings compatibility.
    double max_squint = std::numeric_limits<double>::max();
    /// Stored but not used anywhere upstream; kept for settings compatibility.
    double max_elevation = std::numeric_limits<double>::max();

    [[nodiscard]] double effectiveRadiusKm() const noexcept { return geo::kEarthRadiusKm * k_factor; }

    bool operator==(const BandSetting &) const = default;
};

/// Upstream's default row for `band` (BandSettings.GenerateDefault, values
/// since AirScout V1.3.0.4): k = 1.6/1.6/1.5/1.4 and F1 clearance
/// 0.1/0.1/0.2/0.4 for 50/70/144/432 MHz, k = 1.33 and 0.6 above. Every band
/// gets ground clearance 0 m, max distance 10 km and max squint/elevation 0.
/// Any other value (None, All) gets the BandSetting{} defaults.
[[nodiscard]] BandSetting defaultBandSetting(Band band) noexcept;

} // namespace jetsked
