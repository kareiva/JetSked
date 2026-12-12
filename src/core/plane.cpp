// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Port of AirScout.Core/PlaneCategory.cs.

#include "jetsked/core/plane.h"

#include <array>

namespace jetsked::planecategory {

namespace {
constexpr std::array<std::string_view, 5> kLabels{"None", "Light", "Medium", "Heavy", "Superheavy"};
}

std::string_view label(PlaneCategory category) noexcept
{
    const auto i = static_cast<std::size_t>(category);
    return i < kLabels.size() ? kLabels[i] : std::string_view{};
}

char shortLabel(PlaneCategory category) noexcept
{
    const std::string_view l = label(category);
    return l.empty() ? '\0' : l.front(); // labels already start uppercase
}

PlaneCategory parseLabel(std::string_view text) noexcept
{
    for (std::size_t i = 1; i < kLabels.size(); ++i) {
        if (kLabels[i] == text)
            return static_cast<PlaneCategory>(i);
    }
    return PlaneCategory::None;
}

} // namespace jetsked::planecategory
