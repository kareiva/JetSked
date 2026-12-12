// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <string_view>

/// Aircraft reference data, positions and nearest-plane logic.
namespace jetsked::aircraft {

/// Name of this module; also the suffix of its logging category "jetsked.aircraft".
[[nodiscard]] std::string_view moduleName() noexcept;

} // namespace jetsked::aircraft
