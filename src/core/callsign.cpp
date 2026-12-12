// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Port of ScoutBase.Core/Callsign.cs: Cut and Check.

#include "jetsked/core/callsign.h"

#include <algorithm>

namespace jetsked::callsign {

namespace {

constexpr bool isDigit(char c) noexcept
{
    return c >= '0' && c <= '9';
}
constexpr bool isLetter(char c) noexcept
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

// Removes "/xyz" when the slash is within the last 4 characters.
void dropSuffix(std::string &call)
{
    const auto slash = call.find('/');
    // Deviation D14: upstream also entered this branch when there was no
    // slash left and the call was at most 3 characters long; its
    // String.Remove(-1, ...) then threw and Cut returned "".
    if (slash != std::string::npos && slash + 4 >= call.size())
        call.erase(slash);
}

} // namespace

// port of ScoutBase.Core/Callsign.cs:Cut
std::string cut(std::string_view text)
{
    // Upstream's `call.Trim().ToUpper();` discards its result, so Cut neither
    // trims nor changes the case.
    std::string call(text);
    if (call.find('/') == std::string::npos)
        return call;
    dropSuffix(call); // cut off the rear part
    if (const auto slash = call.find('/'); slash != std::string::npos)
        call.erase(0, slash + 1); // then the front part, if any
    dropSuffix(call);             // and the rear part again
    return call;
}

// port of ScoutBase.Core/Callsign.cs:Check
bool isValid(std::string_view text)
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
        text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
        text.remove_suffix(1);
    if (text.empty())
        return false;

    std::string call(text);
    std::ranges::transform(call, call.begin(), [](char c) {
        return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
    });

    // allowed characters
    if (!std::ranges::all_of(call, [](char c) { return isLetter(c) || isDigit(c) || c == '/'; }))
        return false;
    // position and number of slashes
    if (call.front() == '/' || call.back() == '/')
        return false;
    if (std::ranges::count(call, '/') > 2)
        return false;

    call = cut(call);
    if (call.size() < 3)
        return false;

    // (upstream threw on a short call and returned false; the index checks below do the same)
    const auto at = [&call](std::size_t i) { return i < call.size() ? call[i] : '\0'; };
    if (isDigit(at(0))) // e.g. 9A5O: digit, letter, digit
        return isLetter(at(1)) && isDigit(at(2));
    if (isLetter(at(1))) // e.g. DL0GTH: letter, letter, digit
        return isDigit(at(2));
    // letter, digit, ...
    return isLetter(at(2))     // e.g. G7RAU
           || isLetter(at(3)); // e.g. T91CO
}

} // namespace jetsked::callsign
