// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Maidenhead locators. Port of ScoutBase.Core/MaidenheadLocator.cs
// (G. Monz, DK7IO) and the PositionInRectangle parts of GeographicalPoint.cs.
//
// Precision is counted in character *pairs*, as upstream: 1 = "JO",
// 2 = "JO50", 3 = "JO50vs", 4 = "JO50vs48", 5 = "JO50vs48ax", up to 9.

#include "jetsked/core/geo.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace jetsked::maidenhead {

inline constexpr int kMinPairs = 1;
inline constexpr int kMaxPairs = 9;

/// Which point of the locator's rectangle a conversion returns.
/// Same members and order as upstream's PositionInRectangle.
enum class Position : std::uint8_t {
    TopLeft,
    TopMiddle,
    TopRight,
    BottomLeft,
    BottomMiddle,
    BottomRight,
    MiddleLeft,
    MiddleRight,
    MiddleMiddle,
};

enum class SubGridsFilter : std::uint8_t { All, Top, Bottom, Left, Right };

/// True if `loc` is a valid locator of 1–9 pairs, in either letter case.
/// Port of MaidenheadLocator.Check, except that the first pair must be A–R
/// (upstream accepted A–X there; deviation D12).
[[nodiscard]] bool isValid(std::string_view loc) noexcept;

/// The locator containing `p`, `pairs` pairs long (clamped to 1–9). Letters
/// after the first pair are lowercase when `small` is true. With
/// `autolength`, the result grows from 3 pairs up to `pairs` for as long as
/// `p` is not the centre of the shorter locator. Returns nothing if `p` is
/// out of range. Port of MaidenheadLocator.LocFromLatLon; latitude 90 and
/// longitude 180 fall into the last field as documented (deviation D13).
[[nodiscard]] std::optional<std::string> fromLatLon(const geo::GeoPoint &p, bool small, int pairs,
                                                    bool autolength = false);

/// A point of the locator's rectangle (default: its centre). Returns nothing
/// for an invalid locator. Port of MaidenheadLocator.LatLonFromLoc.
[[nodiscard]] std::optional<geo::GeoPoint> toLatLon(std::string_view loc,
                                                    Position position = Position::MiddleMiddle);

/// The locator's rectangle. Port of MaidenheadLocator.BoundsFromLoc.
[[nodiscard]] std::optional<geo::GeoRect> bounds(std::string_view loc);

/// True if `p` is not the centre of its locator of `pairs` pairs, i.e. it is
/// a real position and not one derived from a locator.
/// Port of MaidenheadLocator.IsPrecise.
[[nodiscard]] bool isPrecise(const geo::GeoPoint &p, int pairs);

/// `loc` with the first pair uppercase and the rest in the requested case.
/// Returns nothing for an invalid locator. Port of MaidenheadLocator.Convert.
[[nodiscard]] std::optional<std::string> normalize(std::string_view loc, bool small);

/// The locators one pair longer that lie inside `loc` (all of them, or one
/// edge row/column). No character check, as upstream; an odd-length `loc`
/// gives an empty list. Port of MaidenheadLocator.GetSubGrids.
[[nodiscard]] std::vector<std::string> subGrids(std::string_view loc, SubGridsFilter filter, bool small,
                                                bool reverse);

} // namespace jetsked::maidenhead
