// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Strong unit types. Upstream mixed feet/metres, knots/km/h and degrees/radians
// freely; JetSked converts at the feed boundary and keeps SI-ish units inside
// (AGENTS.md §5). Construction is explicit, so units cannot mix by accident.

#include <compare>
#include <numbers>

namespace jetsked::units {

template <typename Tag> class Quantity {
public:
    constexpr Quantity() = default;
    constexpr explicit Quantity(double value) : m_value(value) {}

    [[nodiscard]] constexpr double value() const noexcept { return m_value; }

    constexpr auto operator<=>(const Quantity &) const = default;

    constexpr Quantity operator+(Quantity rhs) const { return Quantity{m_value + rhs.m_value}; }
    constexpr Quantity operator-(Quantity rhs) const { return Quantity{m_value - rhs.m_value}; }
    constexpr Quantity operator-() const { return Quantity{-m_value}; }
    constexpr Quantity operator*(double k) const { return Quantity{m_value * k}; }
    constexpr Quantity operator/(double k) const { return Quantity{m_value / k}; }
    constexpr double operator/(Quantity rhs) const { return m_value / rhs.m_value; }
    constexpr Quantity &operator+=(Quantity rhs)
    {
        m_value += rhs.m_value;
        return *this;
    }
    constexpr Quantity &operator-=(Quantity rhs)
    {
        m_value -= rhs.m_value;
        return *this;
    }

private:
    double m_value = 0.0;
};

template <typename Tag> constexpr Quantity<Tag> operator*(double k, Quantity<Tag> q)
{
    return q * k;
}

// clang-format off
struct MetersTag {};          using Meters = Quantity<MetersTag>;
struct KilometersTag {};      using Kilometers = Quantity<KilometersTag>;
struct FeetTag {};            using Feet = Quantity<FeetTag>;
struct KnotsTag {};           using Knots = Quantity<KnotsTag>;
struct MetersPerSecondTag {}; using MetersPerSecond = Quantity<MetersPerSecondTag>;
struct KilometersPerHourTag {}; using KilometersPerHour = Quantity<KilometersPerHourTag>;
struct DegreesTag {};         using Degrees = Quantity<DegreesTag>;
struct RadiansTag {};         using Radians = Quantity<RadiansTag>;
struct MegahertzTag {};       using Megahertz = Quantity<MegahertzTag>;
// clang-format on

inline constexpr double kMetersPerFoot = 0.3048;       // exact (international foot)
inline constexpr double kMetersPerNauticalMile = 1852; // exact

// Length
constexpr Meters toMeters(Feet f)
{
    return Meters{f.value() * kMetersPerFoot};
}
constexpr Meters toMeters(Kilometers km)
{
    return Meters{km.value() * 1000.0};
}
constexpr Feet toFeet(Meters m)
{
    return Feet{m.value() / kMetersPerFoot};
}
constexpr Kilometers toKilometers(Meters m)
{
    return Kilometers{m.value() / 1000.0};
}

// Speed
constexpr MetersPerSecond toMetersPerSecond(Knots kt)
{
    return MetersPerSecond{kt.value() * kMetersPerNauticalMile / 3600.0};
}
constexpr MetersPerSecond toMetersPerSecond(KilometersPerHour kmh)
{
    return MetersPerSecond{kmh.value() / 3.6};
}
constexpr Knots toKnots(MetersPerSecond ms)
{
    return Knots{ms.value() * 3600.0 / kMetersPerNauticalMile};
}
constexpr KilometersPerHour toKilometersPerHour(MetersPerSecond ms)
{
    return KilometersPerHour{ms.value() * 3.6};
}

// Angle
constexpr Radians toRadians(Degrees d)
{
    return Radians{d.value() * std::numbers::pi / 180.0};
}
constexpr Degrees toDegrees(Radians r)
{
    return Degrees{r.value() * 180.0 / std::numbers::pi};
}

namespace literals {
constexpr Meters operator""_m(long double v)
{
    return Meters{static_cast<double>(v)};
}
constexpr Meters operator""_m(unsigned long long v)
{
    return Meters{static_cast<double>(v)};
}
constexpr Kilometers operator""_km(long double v)
{
    return Kilometers{static_cast<double>(v)};
}
constexpr Kilometers operator""_km(unsigned long long v)
{
    return Kilometers{static_cast<double>(v)};
}
constexpr Feet operator""_ft(long double v)
{
    return Feet{static_cast<double>(v)};
}
constexpr Feet operator""_ft(unsigned long long v)
{
    return Feet{static_cast<double>(v)};
}
constexpr Knots operator""_kt(long double v)
{
    return Knots{static_cast<double>(v)};
}
constexpr Knots operator""_kt(unsigned long long v)
{
    return Knots{static_cast<double>(v)};
}
constexpr Degrees operator""_deg(long double v)
{
    return Degrees{static_cast<double>(v)};
}
constexpr Degrees operator""_deg(unsigned long long v)
{
    return Degrees{static_cast<double>(v)};
}
} // namespace literals

} // namespace jetsked::units
