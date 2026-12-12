// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/elevation/model.h"

namespace jetsked::elevation::model {

std::string_view name(Model m) noexcept
{
    switch (m) {
    case Model::Globe: return "globe";
    case Model::Glo90: return "glo90";
    case Model::Glo30: return "glo30";
    }
    return {};
}

std::string_view upstreamSlot(Model m) noexcept
{
    switch (m) {
    case Model::Globe: return "GLOBE";
    case Model::Glo90: return "SRTM3";
    case Model::Glo30: return "SRTM1";
    }
    return {};
}

std::optional<Model> parse(std::string_view text) noexcept
{
    for (const Model m : kModels) {
        if (name(m) == text)
            return m;
    }
    return std::nullopt;
}

std::optional<Model> fromId(std::uint8_t id) noexcept
{
    if (id >= 1 && id <= 3)
        return static_cast<Model>(id);
    return std::nullopt;
}

// port of ScoutBase.Elevation/ElevationDatabase.cs:GetDefaultStepWidth
// (SRTM1 → 30, SRTM3 → 90, anything else → 1000)
double defaultStepWidthM(Model m) noexcept
{
    switch (m) {
    case Model::Glo30: return 30.0;
    case Model::Glo90: return 90.0;
    case Model::Globe: return 1000.0;
    }
    return 1000.0;
}

} // namespace jetsked::elevation::model
