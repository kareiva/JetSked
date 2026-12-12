// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <string_view>

/// Shared infrastructure used by every other module.
namespace jetsked::core {

/// Name of this module; also the suffix of its logging category "jetsked.core".
[[nodiscard]] std::string_view moduleName() noexcept;

} // namespace jetsked::core
