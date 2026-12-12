// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// .jskt elevation tiles (docs/elevation-format.md, version 1).

#include "jetsked/core/geo.h"
#include "jetsked/core/result.h"
#include "jetsked/elevation/model.h"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace jetsked::elevation {

/// The 1° × 1° cell a tile covers, named by its south-west corner.
struct TileKey {
    int south = 0; ///< -90 … 89
    int west = 0;  ///< -180 … 179

    auto operator<=>(const TileKey &) const = default;
};

/// The tile containing \p p. 90°N belongs to the 89° row and 180°E to the
/// 179° column.
[[nodiscard]] TileKey tileKeyFor(const geo::GeoPoint &p) noexcept;

/// "N54E025", "S12W077".
[[nodiscard]] std::string tileName(TileKey key);

/// "N54/N54E025.jskt": the tile's path below the model directory.
[[nodiscard]] std::string tileRelPath(TileKey key);

/// Inverse of tileName(); strict (upper case, fixed width, in range).
[[nodiscard]] std::optional<TileKey> parseTileName(std::string_view name) noexcept;

struct TileHeader {
    Model model = Model::Globe;
    std::int16_t south = 0;
    std::int16_t west = 0;
    std::uint32_t rows = 0;
    std::uint32_t cols = 0;
    double lat0 = 0.0; ///< centre latitude of row 0 (northernmost)
    double lon0 = 0.0; ///< centre longitude of column 0 (westernmost)
    double dlat = 0.0; ///< row spacing, degrees, positive
    double dlon = 0.0; ///< column spacing, degrees, positive
    std::int16_t min = kNoData;
    std::int16_t max = kNoData;
    std::uint32_t crc32 = 0;
};

inline constexpr std::size_t kTileHeaderSize = 64;
inline constexpr std::uint16_t kTileFormatVersion = 1;

/// A decoded tile: header plus rows × cols elevations [m], north row first.
class Tile {
public:
    Tile(TileHeader header, std::vector<std::int16_t> samples);

    [[nodiscard]] const TileHeader &header() const noexcept { return m_header; }
    [[nodiscard]] TileKey key() const noexcept { return {.south = m_header.south, .west = m_header.west}; }
    [[nodiscard]] std::uint32_t rows() const noexcept { return m_header.rows; }
    [[nodiscard]] std::uint32_t cols() const noexcept { return m_header.cols; }
    [[nodiscard]] std::span<const std::int16_t> samples() const noexcept { return m_samples; }

    /// Sample at (row, col); both must be in range.
    [[nodiscard]] std::int16_t at(std::uint32_t row, std::uint32_t col) const noexcept
    {
        return m_samples[(static_cast<std::size_t>(row) * m_header.cols) + col];
    }

    /// Fractional grid position of a latitude/longitude (may lie outside the tile).
    [[nodiscard]] double rowOf(double lat_deg) const noexcept
    {
        return (m_header.lat0 - lat_deg) / m_header.dlat;
    }
    [[nodiscard]] double colOf(double lon_deg) const noexcept
    {
        return (lon_deg - m_header.lon0) / m_header.dlon;
    }

    /// Position of grid point (row, col), which may lie outside the tile.
    [[nodiscard]] double latOf(double row) const noexcept { return m_header.lat0 - (row * m_header.dlat); }
    [[nodiscard]] double lonOf(double col) const noexcept { return m_header.lon0 + (col * m_header.dlon); }

    [[nodiscard]] std::size_t memoryBytes() const noexcept { return m_samples.size() * sizeof(std::int16_t); }

private:
    TileHeader m_header;
    std::vector<std::int16_t> m_samples;
};

/// CRC-32 (zlib/IEEE polynomial) of \p data.
[[nodiscard]] std::uint32_t crc32(std::span<const std::byte> data) noexcept;

/// Decode a complete .jskt file. Rejects bad magic, any version other than 1,
/// truncated or oversized data, implausible geometry, zstd errors and CRC
/// mismatches.
[[nodiscard]] Result<Tile> decodeTile(std::span<const std::byte> data);

/// Read and decode a .jskt file.
[[nodiscard]] Result<Tile> readTile(const std::filesystem::path &path);

/// Encode a tile (row-delta + zstd). \p header's min, max and crc32 are
/// recomputed. Used by tests and tools; the published tiles come from
/// tools/elevation/build_tiles.py, which writes the same format.
[[nodiscard]] Result<std::vector<std::byte>>
encodeTile(TileHeader header, std::span<const std::int16_t> samples, int zstd_level = 3);

} // namespace jetsked::elevation
