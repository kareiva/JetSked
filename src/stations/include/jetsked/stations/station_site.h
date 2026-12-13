// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Where a station actually stands, with its ground elevation. Port of the
// LocationFind* wrappers in AirScout/MapDlg.cs (~3551–3640): elevation at
// the stored position and, with best-case elevation on, the highest point of
// the 6-character square for stations known only by their locator.

#include "jetsked/core/geo.h"
#include "jetsked/elevation/elevation_path.h"
#include "jetsked/stations/station_db.h"

namespace jetsked::stations {

struct StationSite {
    Location location;        ///< position moved to the best-case point if used
    double elevation_m = 0.0; ///< ground elevation at location.position
    bool best_case = false;   ///< the position is the highest point of the square
    bool complete = true;     ///< false if a tile was missing (elevation may be 0)
};

/// The highest terrain point inside \p box, sampled every \p step_m.
/// Port of ElevationDatabase.GetMaxElvLoc, which read a per-locator maximum
/// that JetSked's tiles do not store; JetSked scans the square instead.
struct HighestPoint {
    geo::GeoPoint position;
    double elevation_m = 0.0;
    bool complete = true;
};
[[nodiscard]] HighestPoint highestPoint(const geo::GeoRect &box, const elevation::ElevationFn &elevation,
                                        double step_m);

/// Resolve \p l: look up its elevation; if \p best_case is set and the
/// position is a locator centre (not maidenhead::isPrecise at 3 pairs), move
/// it to the highest point of its 6-character square.
[[nodiscard]] StationSite resolveSite(const Location &l, const elevation::ElevationFn &elevation,
                                      bool best_case, double step_m);

} // namespace jetsked::stations
