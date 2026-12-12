// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <string_view>

/// Signal-level database.
namespace jetsked::signals {

/// Name of this module; also the suffix of its logging category "jetsked.signals".
[[nodiscard]] std::string_view moduleName() noexcept;

} // namespace jetsked::signals
