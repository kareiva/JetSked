// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <string_view>

/// Win-Test/AirScout UDP protocol, built-in web server, updaters.
namespace jetsked::net {

/// Name of this module; also the suffix of its logging category "jetsked.net".
[[nodiscard]] std::string_view moduleName() noexcept;

} // namespace jetsked::net
