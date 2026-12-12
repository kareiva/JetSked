// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/adsb/adsb.h"

#include "jetsked/adsb/logging.h"

namespace jetsked::adsb {

std::string_view moduleName() noexcept
{
    return "adsb";
}

} // namespace jetsked::adsb
