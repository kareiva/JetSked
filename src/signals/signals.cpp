// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/signals/signals.h"

#include "jetsked/signals/logging.h"

namespace jetsked::signals {

std::string_view moduleName() noexcept
{
    return "signals";
}

} // namespace jetsked::signals
