// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Amateur radio bands. Port of ScoutBase.Core/Band.cs. The enum values are
// the band's frequency in MHz, as upstream, because they appear on disk and
// on the wire.

#include <array>
#include <optional>
#include <span>
#include <string_view>

namespace jetsked {

enum class Band : int {
    None = 0,
    B50M = 50,
    B70M = 70,
    B144M = 144,
    B432M = 432,
    B1_2G = 1296,
    B2_3G = 2320,
    B3_4G = 3400,
    B5_7G = 5760,
    B10G = 10368,
    B24G = 24048,
    B47G = 47088,
    B76G = 76032,
    All = 999999999,
};

namespace bands {

/// The real bands (no None, no All), in ascending frequency.
inline constexpr std::array<Band, 12> kAll{Band::B50M,  Band::B70M,  Band::B144M, Band::B432M,
                                           Band::B1_2G, Band::B2_3G, Band::B3_4G, Band::B5_7G,
                                           Band::B10G,  Band::B24G,  Band::B47G,  Band::B76G};

/// Display text: "144M", "1.2G", "None", "All" (upstream StringCustomAttribute).
[[nodiscard]] std::string_view label(Band band) noexcept;

/// Upstream enum name: "B144M", "B1_2G", "BNONE", "BALL" (used in settings and on the wire).
[[nodiscard]] std::string_view enumName(Band band) noexcept;

/// Parses a display label, case-insensitively, ignoring surrounding blanks
/// for "none"/"all". Unknown text gives Band::None, as upstream.
/// Port of Bands.ParseStringValue.
[[nodiscard]] Band parseLabel(std::string_view text) noexcept;

/// Parses an upstream enum name ("B144M"); nothing if unknown.
[[nodiscard]] std::optional<Band> parseEnumName(std::string_view text) noexcept;

/// The next/previous real band, clamped at the ends. A band that is not a
/// real band starts from the first one, as upstream (Bands.Next/Previous).
[[nodiscard]] Band next(Band band) noexcept;
[[nodiscard]] Band previous(Band band) noexcept;

[[nodiscard]] constexpr double toMHz(Band band) noexcept
{
    return static_cast<double>(static_cast<int>(band));
}
[[nodiscard]] constexpr double toHz(Band band) noexcept
{
    return static_cast<int>(band) * 1000000.0;
}
[[nodiscard]] constexpr double toGHz(Band band) noexcept
{
    return static_cast<int>(band) / 1000.0;
}

} // namespace bands
} // namespace jetsked
