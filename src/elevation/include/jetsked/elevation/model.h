// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Elevation models. JetSked's models fill upstream's ELEVATIONMODEL slots
// (ScoutBase.Elevation/ElevationModel.cs): globe → GLOBE, glo90 → SRTM3,
// glo30 → SRTM1. See docs/data-sources.md §2 and docs/elevation-format.md.

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace jetsked::elevation {

/// Values are the model ids stored in .jskt headers; they also match
/// upstream's ELEVATIONMODEL numbers for the slot each model fills.
enum class Model : std::uint8_t {
    Globe = 1, ///< NOAA GLOBE, 30″ (~1 km)
    Glo90 = 2, ///< Copernicus GLO-90, 3″ (~90 m), upstream SRTM3 slot
    Glo30 = 3, ///< Copernicus GLO-30, 1″ (~30 m), upstream SRTM1 slot
};

inline constexpr std::array<Model, 3> kModels{Model::Globe, Model::Glo90, Model::Glo30};

/// Elevation value meaning "no data" in a tile.
inline constexpr std::int16_t kNoData = -32768;

namespace model {

/// "globe", "glo90", "glo30": directory and manifest name.
[[nodiscard]] std::string_view name(Model m) noexcept;

/// Name of the upstream slot the model fills: "GLOBE", "SRTM3", "SRTM1".
[[nodiscard]] std::string_view upstreamSlot(Model m) noexcept;

[[nodiscard]] std::optional<Model> parse(std::string_view name) noexcept;

/// Model id from a .jskt header byte.
[[nodiscard]] std::optional<Model> fromId(std::uint8_t id) noexcept;

/// Sampling step for elevation paths: 1000, 90 and 30 m.
/// Port of ScoutBase.Elevation/ElevationDatabase.cs:GetDefaultStepWidth.
[[nodiscard]] double defaultStepWidthM(Model m) noexcept;

} // namespace model
} // namespace jetsked::elevation
