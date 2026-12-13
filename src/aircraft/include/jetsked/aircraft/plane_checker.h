// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Plausibility checks for plane reports. Port of
// AirScout.Aircrafts/PlaneInfoChecker.cs (Check, Check_Hex) and
// PlaneInfoConverter.To_Call(s, false).
//
// Unlike upstream:
// - NaN and infinite values are rejected (upstream's comparisons let NaN pass);
// - the callsign needs no airline in the database, and a plane without a
//   callsign is kept, shown by its hex address (deviation D9);
// - ground traffic is rejected by the feeds, which know the ground flag
//   (VersionHistory 1.4.2.0).

#include "jetsked/core/plane.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace jetsked::aircraft {

/// The highest altitude accepted: upstream's 100000 ft.
inline constexpr double kMaxAltitudeM = 30'480.0;
/// The highest ground speed accepted: upstream Check's 5000 kt.
inline constexpr double kMaxSpeedMps = 2'572.2;

enum class Rejection : std::uint8_t { None, Hex, Call, Time, Position, Altitude, Track, Speed };

/// A 6-digit ICAO address in upper case, or nullopt. Port of Check_Hex.
[[nodiscard]] std::optional<std::string> normalizedHex(std::string_view hex);

/// The trimmed, upper-cased flight callsign; "" if there is none; nullopt
/// if it is implausible (shorter than 4 characters, or not A–Z/0–9).
/// Port of To_Call(s, false), stricter on characters.
[[nodiscard]] std::optional<std::string> normalizedCall(std::string_view call);

/// Why \p p is rejected, or Rejection::None. Port of PlaneInfoChecker.Check.
[[nodiscard]] Rejection check(const PlaneInfo &p) noexcept;

[[nodiscard]] inline bool isValid(const PlaneInfo &p) noexcept
{
    return check(p) == Rejection::None;
}

} // namespace jetsked::aircraft
