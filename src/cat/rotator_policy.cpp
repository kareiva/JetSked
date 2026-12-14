// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/cat/rotator_policy.h"

#include <algorithm>
#include <cmath>

namespace jetsked::cat {

double normalizedAzimuthDeg(double az_deg) noexcept
{
    if (!std::isfinite(az_deg))
        return 0.0;
    double a = std::fmod(az_deg, 360.0);
    if (a < 0.0)
        a += 360.0;
    return a >= 360.0 ? 0.0 : a; // fmod of a tiny negative number plus 360
}

double azimuthDifferenceDeg(double a_deg, double b_deg) noexcept
{
    const double d = std::fabs(normalizedAzimuthDeg(a_deg) - normalizedAzimuthDeg(b_deg));
    return std::min(d, 360.0 - d);
}

std::optional<RotatorPosition> RotatorPolicy::setEnabled(bool on, Clock::time_point now)
{
    m_enabled = on;
    m_last_sent.reset();
    if (!on)
        return std::nullopt;
    return offer(true, now);
}

std::optional<RotatorPosition> RotatorPolicy::setDx(std::optional<double> az_deg, Clock::time_point now)
{
    if (az_deg && !std::isfinite(*az_deg))
        az_deg.reset();
    m_dx_az_deg = az_deg ? std::optional(normalizedAzimuthDeg(*az_deg)) : std::nullopt;
    if (!m_plane_id.empty() || !m_dx_az_deg)
        return std::nullopt; // the plane keeps the antenna; no DX: stay put
    return offer(true, now);
}

std::optional<RotatorPosition> RotatorPolicy::setPlane(const std::string &id, double az_deg, double el_deg,
                                                       Clock::time_point now)
{
    if (id.empty() || !std::isfinite(az_deg) || !std::isfinite(el_deg))
        return std::nullopt;
    const bool selection = id != m_plane_id;
    m_plane_id = id;
    m_plane = {.az_deg = normalizedAzimuthDeg(az_deg), .el_deg = std::clamp(el_deg, 0.0, 90.0)};
    return offer(selection, now);
}

std::optional<RotatorPosition> RotatorPolicy::clearPlane(Clock::time_point now)
{
    if (m_plane_id.empty())
        return std::nullopt;
    m_plane_id.clear();
    return offer(true, now);
}

RotatorPolicy::Target RotatorPolicy::target() const noexcept
{
    if (!m_plane_id.empty())
        return Target::Plane;
    return m_dx_az_deg ? Target::Dx : Target::None;
}

std::optional<RotatorPosition> RotatorPolicy::wanted() const
{
    switch (target()) {
    case Target::Plane:
        return RotatorPosition{.az_deg = m_plane.az_deg,
                               .el_deg = m_config.has_elevation ? m_plane.el_deg : 0.0};
    case Target::Dx:
    case Target::None: break;
    }
    if (m_dx_az_deg)
        return RotatorPosition{.az_deg = *m_dx_az_deg, .el_deg = 0.0};
    return std::nullopt;
}

std::optional<RotatorPosition> RotatorPolicy::offer(bool selection, Clock::time_point now)
{
    if (!m_enabled)
        return std::nullopt;
    const auto want = wanted();
    if (!want)
        return std::nullopt;
    if (m_last_sent) {
        if (!selection && now - m_last_sent_at < m_config.interval)
            return std::nullopt;
        const double min = std::max(0.0, m_config.min_angle_deg);
        // 0 sends every change; a repeat of the same position is never sent
        const bool az_moved = azimuthDifferenceDeg(want->az_deg, m_last_sent->az_deg) >= min;
        const bool el_moved = std::fabs(want->el_deg - m_last_sent->el_deg) >= min;
        if ((!az_moved && !el_moved) || *want == *m_last_sent)
            return std::nullopt;
    }
    m_last_sent = want;
    m_last_sent_at = now;
    return want;
}

} // namespace jetsked::cat
