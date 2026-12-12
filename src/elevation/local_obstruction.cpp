// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/elevation/local_obstruction.h"

#include <cmath>
#include <utility>

namespace jetsked::elevation {

namespace {

bool inRange(int deg) noexcept
{
    return deg >= 0 && std::cmp_less(deg, LocalObstruction::kBearings);
}

} // namespace

bool LocalObstruction::set(int deg, double dist_m, double height_m) noexcept
{
    if (!inRange(deg))
        return false;
    const auto i = static_cast<std::size_t>(deg);
    m_dist_m[i] = dist_m;
    m_height_m[i] = height_m;
    return true;
}

// port of ScoutBase.Elevation/LocalObstruction.cs:GetDistance
double LocalObstruction::distanceM(int deg) const noexcept
{
    return inRange(deg) ? m_dist_m[static_cast<std::size_t>(deg)] : 0.0;
}

// port of ScoutBase.Elevation/LocalObstruction.cs:GetHeight
double LocalObstruction::heightM(int deg) const noexcept
{
    return inRange(deg) ? m_height_m[static_cast<std::size_t>(deg)] : 0.0;
}

// port of ScoutBase.Elevation/LocalObstruction.cs:GetObstruction, guarded (deviation D19)
std::optional<double> LocalObstruction::epsilonRad(double my_height_m, double bearing_deg) const noexcept
{
    if (!std::isfinite(bearing_deg) || std::isnan(my_height_m))
        return std::nullopt;
    // Upstream indexes with (int)bearing; wrap first so 360 and negative
    // bearings select a valid degree.
    double b = std::fmod(bearing_deg, 360.0);
    if (b < 0.0)
        b += 360.0;
    auto i = static_cast<std::size_t>(std::floor(b));
    if (i >= kBearings) // b rounded up to 360.0
        i = 0;
    const double dist_m = m_dist_m[i];
    const double height_m = m_height_m[i];
    if (!(dist_m > 0.0) || std::isnan(height_m))
        return std::nullopt;
    // "assume that local really means local": plain trigonometry, no earth curvature.
    return std::atan((height_m - my_height_m) / dist_m);
}

} // namespace jetsked::elevation
