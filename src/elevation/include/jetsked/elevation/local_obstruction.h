// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Obstructions next to the station (buildings, trees) that the terrain model
// does not know: one distance and height per whole degree of azimuth.
// Port of ScoutBase.Elevation/LocalObstruction.cs (LocalObstructionDesignator),
// without the database bookkeeping.

#include "jetsked/core/geo.h"

#include <array>
#include <cstddef>
#include <optional>

namespace jetsked::elevation {

class LocalObstruction {
public:
    static constexpr std::size_t kBearings = 360;

    LocalObstruction() = default;
    explicit LocalObstruction(const geo::GeoPoint &location) : m_location(location) {}

    [[nodiscard]] const geo::GeoPoint &location() const noexcept { return m_location; }

    /// Set the obstruction at whole degree \p deg (0–359). Returns false and
    /// changes nothing for a degree out of range. Upstream's SetObstruction
    /// has an empty body; the dialog wrote the arrays directly.
    bool set(int deg, double dist_m, double height_m) noexcept;

    /// GetDistance / GetHeight; 0 for a degree out of range.
    [[nodiscard]] double distanceM(int deg) const noexcept;
    [[nodiscard]] double heightM(int deg) const noexcept;

    /// Elevation angle of the obstruction at \p bearing_deg seen from an
    /// antenna \p my_height_m above ground [rad]:
    /// atan((Height − myheight) / Distance), using the whole degree of the
    /// bearing. Port of LocalObstructionDesignator.GetObstruction.
    ///
    /// Returns nullopt ("no obstruction", upstream's double.MinValue at the
    /// call sites) when the entry has no distance (≤ 0) or any input is NaN.
    /// The bearing is wrapped into [0, 360). Upstream divided by zero for an
    /// empty entry (NaN, or +90° blocking every path), and indexed past the
    /// array for a bearing of 360 or below 0 (deviation D19).
    [[nodiscard]] std::optional<double> epsilonRad(double my_height_m, double bearing_deg) const noexcept;

private:
    geo::GeoPoint m_location;
    std::array<double, kBearings> m_dist_m{};
    std::array<double, kBearings> m_height_m{};
};

} // namespace jetsked::elevation
