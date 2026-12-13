// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/stations/station_site.h"

#include "jetsked/core/maidenhead.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace jetsked::stations {

HighestPoint highestPoint(const geo::GeoRect &box, const elevation::ElevationFn &elevation, double step_m)
{
    const geo::GeoPoint centre{.lat_deg = (box.min_lat_deg + box.max_lat_deg) / 2.0,
                               .lon_deg = (box.min_lon_deg + box.max_lon_deg) / 2.0};
    const auto c = elevation(centre);
    HighestPoint best{.position = centre, .elevation_m = c.elevation_m, .complete = c.complete};
    if (!(step_m > 0.0))
        return best;
    // metres per degree on the sphere, at the square's latitude
    constexpr double kMPerDegLat = 111'195.0;
    const double m_per_deg_lon =
        kMPerDegLat * std::max(0.01, std::cos(centre.lat_deg * std::numbers::pi / 180.0));
    const double h = box.max_lat_deg - box.min_lat_deg;
    const double w = box.max_lon_deg - box.min_lon_deg;
    // at most 400 × 400 samples, so a 4-character square stays affordable
    const int rows = std::clamp(static_cast<int>(std::ceil(h * kMPerDegLat / step_m)), 1, 400);
    const int cols = std::clamp(static_cast<int>(std::ceil(w * m_per_deg_lon / step_m)), 1, 400);
    for (int i = 0; i <= rows; ++i) {
        for (int j = 0; j <= cols; ++j) {
            const geo::GeoPoint p{.lat_deg = box.min_lat_deg + (h * i / rows),
                                  .lon_deg = box.min_lon_deg + (w * j / cols)};
            const auto s = elevation(p);
            best.complete = best.complete && s.complete;
            if (s.elevation_m > best.elevation_m) {
                best.elevation_m = s.elevation_m;
                best.position = p;
            }
        }
    }
    return best;
}

// port of AirScout/MapDlg.cs:LocationFind / LocationFindOrCreate (best-case part)
StationSite resolveSite(const Location &l, const elevation::ElevationFn &elevation, bool best_case,
                        double step_m)
{
    const auto here = elevation(l.position);
    StationSite site{
        .location = l, .elevation_m = here.elevation_m, .best_case = false, .complete = here.complete};
    if (!best_case || maidenhead::isPrecise(l.position, 3))
        return site;
    const auto square = maidenhead::fromLatLon(l.position, false, 3);
    const auto box = square ? maidenhead::bounds(*square) : std::nullopt;
    if (!box)
        return site;
    const HighestPoint top = highestPoint(*box, elevation, step_m);
    site.location.position = top.position;
    site.location.source = GeoSource::FromBest;
    site.elevation_m = top.elevation_m;
    site.best_case = true;
    site.complete = top.complete;
    return site;
}

} // namespace jetsked::stations
