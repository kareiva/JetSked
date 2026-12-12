// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <string_view>

/// Plane feeds behind the IPlaneFeed interface.
namespace jetsked::planefeeds {

/// Name of this module; also the suffix of its logging category "jetsked.planefeeds".
[[nodiscard]] std::string_view moduleName() noexcept;

} // namespace jetsked::planefeeds
