// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <string_view>

/// Mode-S / ADS-B decoder (port of LibADSB).
namespace jetsked::adsb {

/// Name of this module; also the suffix of its logging category "jetsked.adsb".
[[nodiscard]] std::string_view moduleName() noexcept;

} // namespace jetsked::adsb
