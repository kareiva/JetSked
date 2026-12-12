// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <string_view>

/// Elevation tiles (.jskt), elevation paths and horizons.
namespace jetsked::elevation {

/// Name of this module; also the suffix of its logging category "jetsked.elevation".
[[nodiscard]] std::string_view moduleName() noexcept;

} // namespace jetsked::elevation
