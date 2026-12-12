// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Port of ScoutBase.Core/MaidenheadLocator.cs and GeographicalPoint.cs
// (ShiftPositionInRectangle), plus Utilities.cs:Round.

#include "jetsked/core/maidenhead.h"

#include <algorithm>
#include <cmath>

namespace jetsked::maidenhead {

namespace {

constexpr int kZonesField = 18;     // step 1
constexpr int kZonesOddSteps = 24;  // steps 3, 5, ...
constexpr int kZonesEvenSteps = 10; // steps 2, 4, ...
constexpr double kLowerLat = -90.0;
constexpr double kLowerLon = -180.0;
constexpr double kHeightDeg = 180.0; // zone size for step "0"
constexpr double kWidthDeg = 360.0;

constexpr char upper(char c) noexcept
{
    return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
}
constexpr char lower(char c) noexcept
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

struct StepValues {
    int zones;
    char first;
};

// port of MaidenheadLocator.cs:RetrieveStepValues
constexpr StepValues stepValues(int step, bool small) noexcept
{
    if (step % 2 == 0)
        return {.zones = kZonesEvenSteps, .first = '0'};
    return {.zones = step == 1 ? kZonesField : kZonesOddSteps, .first = (step >= 3 && small) ? 'a' : 'A'};
}

// port of Utilities.cs:Round (MidpointRounding.AwayFromZero == std::round)
double roundToInterval(double value, double interval) noexcept
{
    const auto q = static_cast<int>(std::round(value / interval));
    return q * interval;
}

// port of MaidenheadLocator.cs:GetZone
int zoneOf(double value, double interval) noexcept
{
    const double factor = value / interval;
    auto result = static_cast<int>(factor);
    // Numerical correction: a value a hair below a zone boundary belongs to the next zone.
    const double rounded = roundToInterval(value, interval);
    const double diff = rounded - value;
    if (diff < 0.0000000000001 && rounded > value)
        ++result;
    return result;
}

// port of GeographicalPoint.cs:ShiftPositionInRectangle
void shift(geo::GeoPoint &p, Position pos, double height, double width) noexcept
{
    switch (pos) {
    case Position::TopLeft:
    case Position::TopMiddle:
    case Position::TopRight: p.lat_deg += height; break;
    case Position::MiddleLeft:
    case Position::MiddleMiddle:
    case Position::MiddleRight: p.lat_deg += height / 2; break;
    default: break;
    }
    switch (pos) {
    case Position::TopRight:
    case Position::MiddleRight:
    case Position::BottomRight: p.lon_deg += width; break;
    case Position::TopMiddle:
    case Position::MiddleMiddle:
    case Position::BottomMiddle: p.lon_deg += width / 2; break;
    default: break;
    }
}

// port of the private MaidenheadLocator.cs:LocFromLatLon (fixed length)
std::optional<std::string> fixedLength(const geo::GeoPoint &p, bool small, int pairs)
{
    if (!geo::isValid(p))
        return std::nullopt;
    pairs = std::clamp(pairs, kMinPairs, kMaxPairs);

    std::string out;
    out.reserve(static_cast<std::size_t>(pairs) * 2);
    double latWork = p.lat_deg - kLowerLat;
    double lonWork = p.lon_deg - kLowerLon;
    double height = kHeightDeg;
    double width = kWidthDeg;

    for (int step = kMinPairs; step <= pairs; ++step) {
        const StepValues sv = stepValues(step, small);
        height /= sv.zones;
        width /= sv.zones;

        // Deviation D13: upstream returned zone == zones (an invalid
        // character, e.g. "SS00AA" for 90N 180E); clamp to the last zone as
        // upstream's own documentation describes.
        const int lonZone = std::min(zoneOf(lonWork, width), sv.zones - 1);
        out.push_back(static_cast<char>(sv.first + lonZone));
        const int latZone = std::min(zoneOf(latWork, height), sv.zones - 1);
        out.push_back(static_cast<char>(sv.first + latZone));

        if (step <= kMaxPairs - 1) {
            latWork -= latZone * height;
            lonWork -= lonZone * width;
            latWork = std::max(latWork, 0.0); // numerical corrections
            lonWork = std::max(lonWork, 0.0);
        }
    }
    return out;
}

} // namespace

bool isValid(std::string_view loc) noexcept
{
    if (loc.empty() || loc.size() % 2 != 0)
        return false;
    const std::size_t pairs = loc.size() / 2;
    if (pairs < static_cast<std::size_t>(kMinPairs) || pairs > static_cast<std::size_t>(kMaxPairs))
        return false;
    for (std::size_t i = 0; i < loc.size(); ++i) {
        const char c = upper(loc[i]);
        if (i < 2) {
            if (c < 'A' || c > 'R') // deviation D12: upstream allowed up to 'X' here
                return false;
        } else if (i % 4 <= 1) {
            if (c < 'A' || c > 'X')
                return false;
        } else if (c < '0' || c > '9') {
            return false;
        }
    }
    return true;
}

// port of the public MaidenheadLocator.cs:LocFromLatLon (with autolength)
std::optional<std::string> fromLatLon(const geo::GeoPoint &p, bool small, int pairs, bool autolength)
{
    if (!autolength)
        return fixedLength(p, small, pairs);

    std::optional<std::string> loc;
    int n = 3;
    do {
        loc = fixedLength(p, small, n);
        if (isPrecise(p, n))
            ++n;
        else
            break;
    } while (n <= pairs);
    return loc;
}

// port of MaidenheadLocator.cs:LatLonFromLoc (throws upstream; returns nothing here)
std::optional<geo::GeoPoint> toLatLon(std::string_view loc, Position position)
{
    if (loc.empty() || loc.size() % 2 != 0)
        return std::nullopt;
    const auto pairs = static_cast<int>(loc.size() / 2);
    if (pairs > kMaxPairs)
        return std::nullopt;

    geo::GeoPoint p{.lat_deg = kLowerLat, .lon_deg = kLowerLon};
    double height = kHeightDeg;
    double width = kWidthDeg;
    for (int step = 1; step <= pairs; ++step) {
        const StepValues sv = stepValues(step, false);
        height /= sv.zones;
        width /= sv.zones;

        const auto i = static_cast<std::size_t>(step * 2 - 2);
        const int lonZone = upper(loc[i]) - sv.first;
        const int latZone = upper(loc[i + 1]) - sv.first;
        if (lonZone < 0 || lonZone >= sv.zones || latZone < 0 || latZone >= sv.zones)
            return std::nullopt;
        p.lon_deg += lonZone * width;
        p.lat_deg += latZone * height;
    }
    shift(p, position, height, width);
    return p;
}

// port of MaidenheadLocator.cs:BoundsFromLoc
std::optional<geo::GeoRect> bounds(std::string_view loc)
{
    const auto min = toLatLon(loc, Position::BottomLeft);
    const auto max = toLatLon(loc, Position::TopRight);
    if (!min || !max)
        return std::nullopt;
    return geo::GeoRect{.min_lat_deg = min->lat_deg,
                        .min_lon_deg = min->lon_deg,
                        .max_lat_deg = max->lat_deg,
                        .max_lon_deg = max->lon_deg};
}

// port of MaidenheadLocator.cs:IsPrecise
bool isPrecise(const geo::GeoPoint &p, int pairs)
{
    const auto loc = fixedLength(p, false, pairs);
    if (!loc)
        return false;
    const auto centre = toLatLon(*loc, Position::MiddleMiddle);
    if (!centre)
        return false;
    return std::abs(centre->lat_deg - p.lat_deg) > 0.00001 || std::abs(centre->lon_deg - p.lon_deg) > 0.00001;
}

// port of MaidenheadLocator.cs:Convert
std::optional<std::string> normalize(std::string_view loc, bool small)
{
    if (!isValid(loc))
        return std::nullopt;
    std::string out(loc);
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = (i <= 1 || !small) ? upper(out[i]) : lower(out[i]);
    return out;
}

// port of MaidenheadLocator.cs:GetSubGrids
std::vector<std::string> subGrids(std::string_view loc, SubGridsFilter filter, bool small, bool reverse)
{
    std::vector<std::string> result;
    if (loc.size() % 2 != 0)
        return result;

    const StepValues sv = stepValues(static_cast<int>(loc.size() / 2) + 1, small);
    int wStart = 1;
    int wEnd = sv.zones;
    int hStart = 1;
    int hEnd = sv.zones;
    switch (filter) {
    case SubGridsFilter::Top: hStart = sv.zones; break;
    case SubGridsFilter::Bottom: hEnd = 1; break;
    case SubGridsFilter::Left: wEnd = 1; break;
    case SubGridsFilter::Right: wStart = sv.zones; break;
    case SubGridsFilter::All: break;
    }

    for (int w = wStart; w <= wEnd; ++w) {
        for (int h = hStart; h <= hEnd; ++h) {
            std::string sub(loc);
            sub.push_back(static_cast<char>(sv.first + w - 1));
            sub.push_back(static_cast<char>(sv.first + h - 1));
            result.push_back(std::move(sub));
        }
    }
    if (reverse)
        std::ranges::reverse(result);
    return result;
}

} // namespace jetsked::maidenhead
