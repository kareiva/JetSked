// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Local tile access with an LRU cache, bilinear sampling across tile edges
// and the glo30 → glo90 → 0 m fallback (docs/elevation-format.md).

#include "jetsked/core/geo.h"
#include "jetsked/elevation/model.h"
#include "jetsked/elevation/tile.h"

#include <cstddef>
#include <filesystem>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <unordered_map>
#include <vector>

namespace jetsked::elevation {

/// Tiles of one model under \p dir ($XDG_DATA_HOME/jetsked/elevation/<model>/).
/// Thread-safe.
class TileStore {
public:
    /// \p cache_bytes bounds the decoded tiles kept in memory (a GLO-30 tile
    /// is ~26 MB). At least one tile is always kept.
    TileStore(std::filesystem::path dir, Model model, std::size_t cache_bytes = std::size_t{256} << 20U);

    [[nodiscard]] Model model() const noexcept { return m_model; }
    [[nodiscard]] const std::filesystem::path &directory() const noexcept { return m_dir; }

    /// Restrict the store to the tiles of the model's manifest. A tile not in
    /// the set is open water. Without a set, every tile is looked for on disk.
    void setPublishedTiles(std::optional<std::set<TileKey>> tiles);

    enum class State : std::uint8_t {
        Present,       ///< decoded and returned
        Water,         ///< not published: open water (or withheld, see ElevationSource)
        NotDownloaded, ///< published but not on disk
        Corrupt,       ///< on disk but failed to decode
    };

    struct Lookup {
        State state = State::Water;
        std::shared_ptr<const Tile> tile;
    };

    [[nodiscard]] Lookup tile(TileKey key) const;

    struct Sample {
        std::optional<double> elevation_m; ///< nullopt: no data from this model here
        bool incomplete = false;           ///< a needed tile was published but unavailable
    };

    /// Bilinearly interpolated elevation at \p p. Samples outside the tile come
    /// from the neighbouring tile (nearest sample of its grid); a missing
    /// neighbour repeats this tile's edge. Any no-data corner gives nullopt.
    [[nodiscard]] Sample elevationAt(const geo::GeoPoint &p) const;

    /// Drop every cached tile, e.g. after a download replaced files.
    void clearCache();

private:
    [[nodiscard]] std::optional<std::int16_t> sampleAt(const Tile &t, long row, long col,
                                                       bool &incomplete) const;

    std::filesystem::path m_dir;
    Model m_model;
    std::size_t m_cache_bytes;

    mutable std::mutex m_mutex;
    std::optional<std::set<TileKey>> m_published;
    struct KeyHash {
        std::size_t operator()(const TileKey &k) const noexcept
        {
            return (static_cast<std::size_t>(k.south + 90) * 360U) + static_cast<std::size_t>(k.west + 180);
        }
    };
    mutable std::list<std::pair<TileKey, std::shared_ptr<const Tile>>> m_lru; // front = most recent
    mutable std::unordered_map<TileKey, decltype(m_lru)::iterator, KeyHash> m_index;
    mutable std::size_t m_cached_bytes = 0;
};

/// Elevation for one selected model, with the fallbacks of the format spec:
/// glo30 falls back to glo90; anything left is 0 m (open water).
class ElevationSource {
public:
    /// \p stores in fallback order, e.g. {glo30, glo90}. Not owned.
    explicit ElevationSource(std::vector<const TileStore *> stores);

    struct Sample {
        double elevation_m = 0.0;
        bool complete = true; ///< false: a published tile was missing or corrupt
    };

    [[nodiscard]] Sample elevationAt(const geo::GeoPoint &p) const;
    [[nodiscard]] Model model() const noexcept;

private:
    std::vector<const TileStore *> m_stores;
};

} // namespace jetsked::elevation
