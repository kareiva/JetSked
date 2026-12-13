// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/aircraft/plane_checker.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace jetsked::aircraft {

namespace {

std::string cleaned(std::string_view s)
{
    std::string out;
    for (const char c : s)
        if (c != '"')
            out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    const auto first = out.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const auto last = out.find_last_not_of(" \t\r\n");
    return out.substr(first, last - first + 1);
}

bool finite(double v) noexcept
{
    return std::isfinite(v);
}

} // namespace

// port of PlaneInfoChecker.Check_Hex
std::optional<std::string> normalizedHex(std::string_view hex)
{
    std::string h = cleaned(hex);
    // readsb marks non-ICAO addresses (TIS-B, anonymous) with a leading '~'
    if (h.size() != 6 ||
        !std::ranges::all_of(h, [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }))
        return std::nullopt;
    return h;
}

// port of PlaneInfoConverter.To_Call(s, false)
std::optional<std::string> normalizedCall(std::string_view call)
{
    std::string c = cleaned(call);
    if (c.empty())
        return c;
    if (c.size() < 4 || c.size() > 8 || c.find("[UNKNOWN]") != std::string::npos ||
        !std::ranges::all_of(c, [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) != 0; }))
        return std::nullopt;
    return c;
}

// port of PlaneInfoChecker.Check
Rejection check(const PlaneInfo &p) noexcept
{
    if (!normalizedHex(p.hex))
        return Rejection::Hex;
    if (!normalizedCall(p.call))
        return Rejection::Call;
    if (p.time.time_since_epoch().count() <= 0)
        return Rejection::Time;
    if (!finite(p.position.lat_deg) || !finite(p.position.lon_deg) || p.position.lat_deg < -90.0 ||
        p.position.lat_deg > 90.0 || p.position.lon_deg < -180.0 || p.position.lon_deg > 180.0)
        return Rejection::Position;
    if (!finite(p.alt_m) || p.alt_m < 0.0 || p.alt_m > kMaxAltitudeM)
        return Rejection::Altitude;
    if (!finite(p.track_deg) || p.track_deg < 0.0 || p.track_deg > 360.0)
        return Rejection::Track;
    if (!finite(p.speed_mps) || p.speed_mps < 0.0 || p.speed_mps > kMaxSpeedMps)
        return Rejection::Speed;
    return Rejection::None;
}

} // namespace jetsked::aircraft
