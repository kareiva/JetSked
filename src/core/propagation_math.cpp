// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Port of ScoutBase.Core/Propagation.cs. Operation order follows upstream so
// golden values match closely. The (lat, lon) overload of
// SlantRangeFromHeights is not ported: call geo::distanceKm first.

#include "jetsked/core/propagation_math.h"

#include <cmath>
#include <numbers>

namespace jetsked::propagation {

namespace {
constexpr double kPi = std::numbers::pi;
}

// port of ScoutBase.Core/Propagation.cs:AlphaFromDistance
double alphaFromDistance(double dist_km, double radius_km) noexcept
{
    return dist_km / radius_km;
}

// port of ScoutBase.Core/Propagation.cs:SlantRangeFromHeights(h, dist, H, radius)
double slantRangeFromHeights(double h_m, double dist_km, double H_m, double radius_km) noexcept
{
    const double h = h_m / 1000.0;
    const double H = H_m / 1000.0;
    const double alpha = alphaFromDistance(dist_km, radius_km);
    return std::sqrt((radius_km + H) * (radius_km + H) + (radius_km + h) * (radius_km + h) -
                     (2.0 * (radius_km + H) * (radius_km + h) * std::cos(alpha)));
}

// port of ScoutBase.Core/Propagation.cs:EpsilonFromHeights
double epsilonFromHeights(double h_m, double dist_km, double H_m, double radius_km) noexcept
{
    const double d = slantRangeFromHeights(h_m, dist_km, H_m, radius_km);
    const double h = h_m / 1000.0;
    const double H = H_m / 1000.0;
    const double a =
        ((radius_km + H) * (radius_km + H) - (radius_km + h) * (radius_km + h) - d * d) / 2.0 / d;
    return std::asin(a / (radius_km + h));
}

// port of ScoutBase.Core/Propagation.cs:ThetaFromHeights
double thetaFromHeights(double h_m, double dist_km, double H_m, double radius_km) noexcept
{
    const double h = h_m / 1000.0;
    const double H = H_m / 1000.0;
    const double alpha = alphaFromDistance(dist_km, radius_km);
    const double d = std::sqrt((radius_km + h) * (radius_km + h) + (radius_km + H) * (radius_km + H) -
                               2.0 * (radius_km + h) * (radius_km + H) * std::cos(alpha));
    const double a =
        ((radius_km + H) * (radius_km + H) - (radius_km + h) * (radius_km + h) - d * d) / 2.0 / d;
    return std::asin((a + d) / (radius_km + H));
}

// port of ScoutBase.Core/Propagation.cs:HeightFromEpsilon
double heightFromEpsilon(double h_m, double dist_km, double eps_rad, double radius_km) noexcept
{
    const double h = h_m / 1000.0;
    const double beta = kPi / 2.0 + eps_rad;
    const double gamma = kPi - alphaFromDistance(dist_km, radius_km) - beta;
    return ((radius_km + h) * std::sin(beta) / std::sin(gamma) - radius_km) * 1000;
}

// port of ScoutBase.Core/Propagation.cs:DistanceFromEpsilon
double distanceFromEpsilon(double h_m, double H_m, double eps_rad, double radius_km) noexcept
{
    const double h = h_m / 1000.0;
    const double H = H_m / 1000.0;
    const double beta = kPi / 2.0 + eps_rad;
    const double gamma = std::asin((radius_km + h) / (radius_km + H) * std::sin(beta));
    const double alpha = kPi - beta - gamma;
    return alpha * radius_km;
}

// port of ScoutBase.Core/Propagation.cs:F1Radius
double f1RadiusM(double qrg_ghz, double d1_km, double d2_km) noexcept
{
    return std::sqrt(300.0 / qrg_ghz * d1_km * d2_km / (d1_km + d2_km));
}

// port of ScoutBase.Core/Propagation.cs:VisibilityDistance
double visibilityDistanceKm(double h1_m, double h2_m, double radius_km) noexcept
{
    const double h1 = h1_m / 1000.0;
    const double h2 = h2_m / 1000.0;
    return std::sqrt(2 * radius_km) * (std::sqrt(h1) + std::sqrt(h2));
}

// port of ScoutBase.Core/Propagation.cs:DopplerShift
double dopplerShiftHz(double qrg_hz, double speed_mps) noexcept
{
    constexpr double c = 300000000.0; // speed of light as upstream [m/s]
    return qrg_hz - qrg_hz * c / (c + speed_mps);
}

} // namespace jetsked::propagation
