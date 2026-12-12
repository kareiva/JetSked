// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <string_view>

/// Map tile fetching and caching (the map widget lives in app/).
namespace jetsked::maps {

/// Name of this module; also the suffix of its logging category "jetsked.maps".
[[nodiscard]] std::string_view moduleName() noexcept;

} // namespace jetsked::maps
