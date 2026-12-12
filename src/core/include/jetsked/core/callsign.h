// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Amateur radio callsigns. Port of ScoutBase.Core/Callsign.cs (Check and
// Cut). Upstream's Callsign.Prefix, its prefix table and WCCheck.cs have no
// callers and are not ported (deviation D14).

#include <string>
#include <string_view>

namespace jetsked::callsign {

/// The base callsign without portable prefixes or suffixes:
/// "DL/LY2EN/P" -> "LY2EN", "LY2EN/MM" -> "LY2EN", "PA/LY2EN" -> "LY2EN".
/// A trailing part of at most 3 characters counts as a suffix. The case is
/// kept. Port of Callsign.Cut.
[[nodiscard]] std::string cut(std::string_view call);

/// True if `call` looks like an amateur radio callsign: only A–Z, 0–9 and
/// at most two '/', not at either end, and a base call of at least 3
/// characters in one of the shapes 9A5O, DL0GTH, G7RAU or T91CO. Leading
/// and trailing blanks are ignored; the case does not matter.
/// Port of Callsign.Check.
[[nodiscard]] bool isValid(std::string_view call);

} // namespace jetsked::callsign
