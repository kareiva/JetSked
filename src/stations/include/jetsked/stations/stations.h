// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <string_view>

/// Station and QRV database.
namespace jetsked::stations {

/// Name of this module; also the suffix of its logging category "jetsked.stations".
[[nodiscard]] std::string_view moduleName() noexcept;

} // namespace jetsked::stations
