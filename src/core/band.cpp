// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Port of ScoutBase.Core/Band.cs.

#include "jetsked/core/band.h"

#include <algorithm>
#include <cctype>

namespace jetsked::bands {

namespace {

struct Entry {
    Band band;
    std::string_view label;
    std::string_view name;
};

constexpr std::array<Entry, 14> kTable{{
    {.band = Band::None, .label = "None", .name = "BNONE"},
    {.band = Band::B50M, .label = "50M", .name = "B50M"},
    {.band = Band::B70M, .label = "70M", .name = "B70M"},
    {.band = Band::B144M, .label = "144M", .name = "B144M"},
    {.band = Band::B432M, .label = "432M", .name = "B432M"},
    {.band = Band::B1_2G, .label = "1.2G", .name = "B1_2G"},
    {.band = Band::B2_3G, .label = "2.3G", .name = "B2_3G"},
    {.band = Band::B3_4G, .label = "3.4G", .name = "B3_4G"},
    {.band = Band::B5_7G, .label = "5.7G", .name = "B5_7G"},
    {.band = Band::B10G, .label = "10G", .name = "B10G"},
    {.band = Band::B24G, .label = "24G", .name = "B24G"},
    {.band = Band::B47G, .label = "47G", .name = "B47G"},
    {.band = Band::B76G, .label = "76G", .name = "B76G"},
    {.band = Band::All, .label = "All", .name = "BALL"},
}};

const Entry *find(Band band) noexcept
{
    const auto *it = std::ranges::find(kTable, band, &Entry::band);
    return it == kTable.end() ? nullptr : it;
}

bool equalsIgnoreCase(std::string_view a, std::string_view b) noexcept
{
    return std::ranges::equal(a, b, [](char x, char y) {
        return std::toupper(static_cast<unsigned char>(x)) == std::toupper(static_cast<unsigned char>(y));
    });
}

std::string_view trimmed(std::string_view s) noexcept
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
        s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
        s.remove_suffix(1);
    return s;
}

std::ptrdiff_t indexOf(Band band) noexcept
{
    const auto *it = std::ranges::find(kAll, band);
    return it == kAll.end() ? -1 : it - kAll.begin();
}

} // namespace

std::string_view label(Band band) noexcept
{
    const Entry *e = find(band);
    return e ? e->label : std::string_view{};
}

std::string_view enumName(Band band) noexcept
{
    const Entry *e = find(band);
    return e ? e->name : std::string_view{};
}

// port of Band.cs:Bands.ParseStringValue
Band parseLabel(std::string_view text) noexcept
{
    if (equalsIgnoreCase(trimmed(text), "NONE"))
        return Band::None;
    if (equalsIgnoreCase(trimmed(text), "ALL"))
        return Band::All;
    for (const Band b : kAll) {
        if (equalsIgnoreCase(label(b), text))
            return b;
    }
    return Band::None;
}

std::optional<Band> parseEnumName(std::string_view text) noexcept
{
    for (const Entry &e : kTable) {
        if (e.name == text)
            return e.band;
    }
    return std::nullopt;
}

// port of Band.cs:Bands.Next
Band next(Band band) noexcept
{
    const auto last = static_cast<std::ptrdiff_t>(kAll.size()) - 1;
    std::ptrdiff_t i = indexOf(band);
    if (i < 0)
        i = 0;
    else if (i > last - 1)
        i = last - 1;
    return kAll[static_cast<std::size_t>(i + 1)];
}

// port of Band.cs:Bands.Previous
Band previous(Band band) noexcept
{
    const auto last = static_cast<std::ptrdiff_t>(kAll.size()) - 1;
    std::ptrdiff_t i = indexOf(band);
    if (i < 1)
        i = 1;
    else if (i > last)
        i = last;
    return kAll[static_cast<std::size_t>(i - 1)];
}

} // namespace jetsked::bands
