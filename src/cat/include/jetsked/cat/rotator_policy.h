// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// What the rotator is told, and when: the decision part of rotor tracking,
// without sockets or Qt, so that it can be tested on its own.
//
// - The target is the tracked plane while there is one, else the DX station.
// - A selection (rotor tracking switched on, a new DX station, a new plane,
//   tracking stopped and back to the DX station) is sent at once.
// - Updates of the same plane are sent at most once per Config::interval.
// - Nothing is sent while the new position is within Config::min_angle_deg
//   of the last one sent, in azimuth and in elevation.
// - The elevation is the plane's, clamped to [0, 90], if the rotator has an
//   elevation axis (Config::has_elevation); otherwise, and for the DX
//   station, it is 0.
//
// Port of the target choice of AirScout/MapDlg.cs:bw_Track_DoWork (TRACK
// mode: the tracked plane's azimuth and elevation; SINGLE mode: the bearing
// to the DX station, elevation 0, from the DX needle's context menu and from
// ASSHOWPATH). Deviation D63: upstream sent every cycle (about once a
// second) with no minimum change, only pointed at the DX station on request,
// and left the antenna where it was when tracking stopped.

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace jetsked::cat {

/// A rotator position: azimuth in [0, 360), elevation in [0, 90].
struct RotatorPosition {
    double az_deg = 0.0;
    double el_deg = 0.0;
    bool operator==(const RotatorPosition &) const = default;
};

/// \p az_deg in [0, 360); NaN and infinities give 0.
[[nodiscard]] double normalizedAzimuthDeg(double az_deg) noexcept;
/// The smaller angle between two azimuths, in [0, 180].
[[nodiscard]] double azimuthDifferenceDeg(double a_deg, double b_deg) noexcept;

class RotatorPolicy {
public:
    using Clock = std::chrono::steady_clock;

    struct Config {
        /// Shortest time between two positions of the same tracked plane.
        std::chrono::milliseconds interval{std::chrono::seconds{5}};
        /// Smallest change, in azimuth or elevation, worth turning for.
        double min_angle_deg = 5.0;
        /// The rotator turns in elevation too; else the elevation is always 0.
        bool has_elevation = false;
        bool operator==(const Config &) const = default;
    };

    enum class Target : std::uint8_t { None, Dx, Plane };

    void setConfig(const Config &config) noexcept { m_config = config; }
    [[nodiscard]] const Config &config() const noexcept { return m_config; }

    /// Switch rotor tracking on or off. Switching on forgets the last
    /// position sent (the antenna may have been turned by hand) and returns
    /// the current target, if any.
    [[nodiscard]] std::optional<RotatorPosition> setEnabled(bool on, Clock::time_point now);
    [[nodiscard]] bool isEnabled() const noexcept { return m_enabled; }

    /// The bearing from my station to the DX station; nullopt: no DX station.
    /// Sent at once unless a plane is tracked.
    [[nodiscard]] std::optional<RotatorPosition> setDx(std::optional<double> az_deg, Clock::time_point now);
    /// The tracked plane \p id as seen from my station. A new \p id is a
    /// selection (sent at once); the same \p id again is an update (rate-limited).
    [[nodiscard]] std::optional<RotatorPosition> setPlane(const std::string &id, double az_deg, double el_deg,
                                                          Clock::time_point now);
    /// Plane tracking stopped or the plane was lost: back to the DX station.
    [[nodiscard]] std::optional<RotatorPosition> clearPlane(Clock::time_point now);

    [[nodiscard]] Target target() const noexcept;
    /// Where the antenna should point now (whether or not it was sent).
    [[nodiscard]] std::optional<RotatorPosition> wanted() const;
    /// The last position handed out for sending since rotor tracking was switched on.
    [[nodiscard]] const std::optional<RotatorPosition> &lastSent() const noexcept { return m_last_sent; }

private:
    [[nodiscard]] std::optional<RotatorPosition> offer(bool selection, Clock::time_point now);

    Config m_config;
    bool m_enabled = false;
    std::optional<double> m_dx_az_deg;
    std::string m_plane_id; ///< empty: no plane tracked
    RotatorPosition m_plane;
    std::optional<RotatorPosition> m_last_sent;
    Clock::time_point m_last_sent_at;
};

} // namespace jetsked::cat
