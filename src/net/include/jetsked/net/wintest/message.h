// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// Win-Test style UDP frames, wire-compatible with AirScout and Win-Test.
// Port of WinTest/WinTest.cs (wtMessage), which is newer than
// AirScout/WinTest.cs.
//
//   <NAME>: "<src>" "<dst>" "<data>"<extra>?<checksum>     (most messages)
//   ASNEAREST: "<src>" "<dst>" "<data>"<extra><checksum>   (one placeholder)
//
// NAME is the message's enum name as text, never its number. The checksum is
// the byte sum of everything before it, OR 0x80.
//
// Deviations from upstream (docs/upstream-deviations.md D32):
// - Upstream threw on frames without ": " or without the two spaces and
//   relied on the receive loop's catch; decode() returns nullopt instead.
// - Upstream removed every quote from the tail and kept the text after the
//   data's closing quote (Win-Test's " 00 123") inside Data; decode() splits
//   it into extra.
// - encode() drops quotes and replaces non-ASCII bytes with '?' (upstream's
//   Encoding.ASCII did the latter; a quote in a field broke the frame).

#include <QByteArray>
#include <QByteArrayView>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace jetsked::net::wintest {

enum class MessageId : std::uint8_t {
    None = 0,
    Status = 1,
    PktRcvd = 2,
    SetAzimuth = 100,
    SetElevation = 101,
    SetAzEl = 102,
    AsAddWatch = 247,
    AsRemoveWatch = 248,
    AsWatchlist = 249,
    AsSetPath = 252,
    AsShowPath = 253,
    AsNearest = 254,
    Unknown = 255,
};

/// The wire name ("ASSETPATH"); "NONE"/"UNKNOWN" for those two.
[[nodiscard]] std::string_view name(MessageId id) noexcept;
/// Exact, case-sensitive name match as upstream's Enum.Parse; else Unknown.
[[nodiscard]] MessageId messageId(std::string_view name) noexcept;

struct Message {
    MessageId id = MessageId::None;
    std::string src;
    std::string dst;
    std::string data;
    std::string extra; ///< sent verbatim after the data's closing quote

    bool operator==(const Message &) const = default;
};

/// Byte sum of \p bytes, OR 0x80.
[[nodiscard]] std::uint8_t checksum(QByteArrayView bytes) noexcept;

/// The frame for \p m; empty for None and Unknown (upstream sent nothing).
[[nodiscard]] QByteArray encode(const Message &m);

struct Decoded {
    Message message;
    /// The last byte matched the checksum. Upstream computed this but never
    /// checked it, so frames without a checksum are still dispatched.
    bool checksum_ok = false;
};

/// nullopt for frames that are too short or lack the "NAME: src dst" head.
[[nodiscard]] std::optional<Decoded> decode(QByteArrayView frame);

/// Rotator broadcasts (MapDlg.cs:Track_UDP_WinTest and Track_UDP_AirScout).
/// Win-Test style: one SETAZIMUTH, data "AUTO", extra " 00 <az 000>".
[[nodiscard]] std::vector<Message> winTestTracking(std::string_view server_name, double az_deg);
/// AirScout style: SETAZIMUTH, SETELEVATION (" 00 <el 000>") and SETAZEL
/// (" 00 <az F8> <el F8>", invariant culture).
[[nodiscard]] std::vector<Message> airScoutTracking(std::string_view server_name, double az_deg,
                                                    double el_deg);

/// .NET's custom "000" format: rounded half away from zero, at least three
/// digits, a '-' for negatives (none for values that round to zero).
[[nodiscard]] std::string format000(double v);

} // namespace jetsked::net::wintest
