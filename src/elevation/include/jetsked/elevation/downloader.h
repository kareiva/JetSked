// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Downloads .jskt tiles from the JetSked elevation mirror
// (docs/elevation-format.md). Every tile is checked against the manifest's
// size and sha256 and decoded before it replaces a local file.

#include "jetsked/core/geo.h"
#include "jetsked/core/result.h"
#include "jetsked/elevation/manifest.h"
#include "jetsked/elevation/model.h"
#include "jetsked/elevation/tile.h"

#include <QString>
#include <QUrl>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <vector>

namespace jetsked::elevation {

/// The 1° tiles touching the box. A box whose west edge is east of its east
/// edge crosses the antimeridian. Edges on a whole degree do not pull in the
/// next tile (54,25 → 55,26 is the single tile N54E025).
[[nodiscard]] std::vector<TileKey> tilesInBox(const geo::GeoRect &box);

/// \p keys ordered by the distance of each tile's centre from \p centre,
/// nearest first (ties in grid order), so the area around a station is
/// usable before the rest of a large download arrives.
[[nodiscard]] std::vector<TileKey> nearestFirst(std::vector<TileKey> keys, const geo::GeoPoint &centre);

/// A box of about \p radius_km around \p centre (latitude clamped at the
/// poles; longitude crosses the antimeridian when needed). Every point
/// within the radius is inside it.
[[nodiscard]] geo::GeoRect boxAround(const geo::GeoPoint &centre, double radius_km);

/// The User-Agent of elevation downloads: "JetSked/<version>".
[[nodiscard]] QByteArray elevationUserAgent();

struct FetchReport {
    std::size_t requested = 0;     ///< tiles in the box
    std::size_t published = 0;     ///< of those, listed in the manifest (the rest is water)
    std::size_t downloaded = 0;    ///< fetched now
    std::size_t up_to_date = 0;    ///< already on disk with the right sha256
    std::size_t removed = 0;       ///< local tiles no longer published
    std::uint64_t bytes = 0;       ///< bytes downloaded
    std::vector<QString> failures; ///< one message per tile that failed
};

/// Fetches tiles in the calling thread, which needs no running event loop.
/// Use it from a Worker or from jetsked-cli; never from the GUI thread.
class Downloader {
public:
    /// \p mirror is the base URL of index.json; \p elevation_root is
    /// $XDG_DATA_HOME/jetsked/elevation (one subdirectory per model).
    Downloader(QUrl mirror, std::filesystem::path elevation_root);

    using Progress = std::function<void(std::size_t done, std::size_t total)>;

    /// Download index.json and the model's manifest (saved as
    /// <root>/<model>/manifest.json), then every published tile in \p box that
    /// is missing or outdated. Tiles already on disk with the manifest's
    /// sha256 are kept, so an interrupted download resumes where it stopped.
    /// With \p nearest_first, tiles are fetched nearest to that point first.
    /// Tile failures are listed in the report; index and manifest errors and
    /// cancellation fail the whole call.
    [[nodiscard]] Result<FetchReport> fetch(Model model, const geo::GeoRect &box,
                                            const std::stop_token &stop = {}, const Progress &progress = {},
                                            const std::optional<geo::GeoPoint> &nearest_first = {}) const;

    /// The locally saved manifest of \p model, if any.
    [[nodiscard]] Result<Manifest> localManifest(Model model) const;

    /// Per-request transfer timeout (default 60 s).
    void setTimeoutMs(int ms) noexcept { m_timeout_ms = ms; }

private:
    QUrl m_mirror;
    std::filesystem::path m_root;
    int m_timeout_ms = 60'000;
};

} // namespace jetsked::elevation
