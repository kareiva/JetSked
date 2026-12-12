// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <string_view>

/// Rig (CAT) and rotator control via hamlib.
namespace jetsked::cat {

/// Name of this module; also the suffix of its logging category "jetsked.cat".
[[nodiscard]] std::string_view moduleName() noexcept;

} // namespace jetsked::cat
