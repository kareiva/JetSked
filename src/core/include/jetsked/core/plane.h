// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Aircraft reports. Port of AirScout.Core/PlaneCategory.cs and the reported
// fields of AirScout.Core/PlaneInfo.cs.
//
// Unlike upstream (feet, knots), values are SI and converted at the feed
// boundary (AGENTS.md §5). Missing values are std::optional, never sentinel
// numbers. Positions and tracks stay in degrees because the geodesy
// (geo.h) works in degrees, as upstream. The results of the nearest-plane
// calculation (IntQRB, Eps, Theta, Squint, Potential, ...) are not part of
// this struct; they arrive with the GetNearestPlanes port.

#include "jetsked/core/geo.h"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace jetsked {

/// Wake category. Values match upstream's PLANECATEGORY (stored in databases).
enum class PlaneCategory : std::uint8_t {
    None = 0,
    Light = 1,
    Medium = 2,
    Heavy = 3,
    SuperHeavy = 4,
};

namespace planecategory {

/// "None", "Light", "Medium", "Heavy", "Superheavy".
[[nodiscard]] std::string_view label(PlaneCategory category) noexcept;

/// The first letter of the label: "N", "L", "M", "H", "S" (used on the wire,
/// e.g. in Win-Test ASNEAREST replies). Port of GetShortStringValue.
[[nodiscard]] char shortLabel(PlaneCategory category) noexcept;

/// Exact, case-sensitive label match as upstream; anything else is None.
/// Port of PlaneCategories.ParseStringValue.
[[nodiscard]] PlaneCategory parseLabel(std::string_view text) noexcept;

} // namespace planecategory

struct PlaneInfo {
    std::chrono::system_clock::time_point time; ///< UTC time of the report
    std::string call;                           ///< flight callsign, e.g. "DLH4AB"
    std::string reg;                            ///< registration
    std::string hex;                            ///< ICAO 24-bit address, hex
    geo::GeoPoint position;
    double alt_m = 0.0; ///< barometric altitude
    double track_deg = 0.0;
    double speed_mps = 0.0; ///< ground speed
    std::optional<double> vspeed_mps;
    std::string type; ///< ICAO type designator, e.g. "A320"
    std::string manufacturer;
    std::string model;
    PlaneCategory category = PlaneCategory::None;
    std::string from; ///< departure airport
    std::string to;   ///< destination airport
};

} // namespace jetsked
