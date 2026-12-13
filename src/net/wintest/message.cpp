// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/net/wintest/message.h"

#include <array>
#include <cmath>
#include <utility>

namespace jetsked::net::wintest {

namespace {

constexpr std::array<std::pair<MessageId, std::string_view>, 13> kNames{{
    {MessageId::None, "NONE"},
    {MessageId::Status, "STATUS"},
    {MessageId::PktRcvd, "PKTRCVD"},
    {MessageId::SetAzimuth, "SETAZIMUTH"},
    {MessageId::SetElevation, "SETELEVATION"},
    {MessageId::SetAzEl, "SETAZEL"},
    {MessageId::AsAddWatch, "ASADDWATCH"},
    {MessageId::AsRemoveWatch, "ASREMOVEWATCH"},
    {MessageId::AsWatchlist, "ASWATCHLIST"},
    {MessageId::AsSetPath, "ASSETPATH"},
    {MessageId::AsShowPath, "ASSHOWPATH"},
    {MessageId::AsNearest, "ASNEAREST"},
    {MessageId::Unknown, "UNKNOWN"},
}};

/// A field as it may go on the wire: no quotes, ASCII only.
void appendField(QByteArray &out, std::string_view s)
{
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '"')
            continue;
        out.append(u < 0x80 ? c : '?');
    }
}

/// The next token of \p rest up to a space: a quoted string (quotes
/// removed) or a bare word. Port of upstream's Substring(0, IndexOf(" ")),
/// which also simply dropped the quotes.
std::optional<std::string> takeToken(std::string_view &rest)
{
    const auto sp = rest.find(' ');
    if (sp == std::string_view::npos)
        return std::nullopt;
    std::string token;
    for (const char c : rest.substr(0, sp))
        if (c != '"')
            token.push_back(c);
    rest.remove_prefix(sp + 1);
    return token;
}

} // namespace

std::string_view name(MessageId id) noexcept
{
    for (const auto &[i, n] : kNames)
        if (i == id)
            return n;
    return "UNKNOWN";
}

MessageId messageId(std::string_view n) noexcept
{
    for (const auto &[i, s] : kNames)
        if (s == n)
            return i;
    return MessageId::Unknown;
}

std::uint8_t checksum(QByteArrayView bytes) noexcept
{
    std::uint8_t sum = 0;
    for (const char c : bytes)
        sum = static_cast<std::uint8_t>(sum + static_cast<unsigned char>(c));
    return static_cast<std::uint8_t>(sum | 0x80U);
}

QByteArray encode(const Message &m)
{
    if (m.id == MessageId::None || m.id == MessageId::Unknown)
        return {};
    QByteArray out;
    out.append(name(m.id).data(), static_cast<qsizetype>(name(m.id).size()));
    out.append(": \"");
    appendField(out, m.src);
    out.append("\" \"");
    appendField(out, m.dst);
    out.append("\" \"");
    appendField(out, m.data);
    out.append('"');
    appendField(out, m.extra);
    // upstream appends "??" ("?" for ASNEAREST) and overwrites the last one
    // with the checksum of everything before it
    if (m.id != MessageId::AsNearest)
        out.append('?');
    out.append(static_cast<char>(checksum(out)));
    return out;
}

std::optional<Decoded> decode(QByteArrayView frame)
{
    if (frame.size() < 2)
        return std::nullopt;
    const std::string_view text(frame.data(), static_cast<std::size_t>(frame.size()));
    const auto colon = text.find(": ");
    if (colon == std::string_view::npos)
        return std::nullopt;
    Decoded d;
    d.message.id = messageId(text.substr(0, colon));
    std::string_view rest = text.substr(colon + 2);
    auto src = takeToken(rest);
    if (!src)
        return std::nullopt;
    auto dst = takeToken(rest);
    if (!dst || rest.empty())
        return std::nullopt;
    d.message.src = std::move(*src);
    d.message.dst = std::move(*dst);

    rest.remove_suffix(1); // the checksum byte
    // "<data>"<extra>: split at the data's closing quote, if it is quoted
    if (!rest.empty() && rest.front() == '"') {
        const auto close = rest.find('"', 1);
        if (close != std::string_view::npos) {
            d.message.data = std::string(rest.substr(1, close - 1));
            rest.remove_prefix(close + 1);
        } else {
            d.message.data = std::string(rest.substr(1));
            rest = {};
        }
    } else {
        const auto quote = rest.find('"');
        d.message.data = std::string(rest.substr(0, quote));
        rest = quote == std::string_view::npos ? std::string_view{} : rest.substr(quote);
    }
    std::string extra;
    for (const char c : rest)
        if (c != '"')
            extra.push_back(c);
    // the placeholders: "??" became "?<checksum>", so one '?' is left over
    while (!extra.empty() && extra.back() == '?')
        extra.pop_back();
    if (extra.empty())
        while (!d.message.data.empty() && d.message.data.back() == '?')
            d.message.data.pop_back();
    d.message.extra = std::move(extra);

    const auto last = static_cast<std::uint8_t>(frame.back());
    d.checksum_ok = static_cast<std::uint8_t>(last | 0x80U) == checksum(frame.first(frame.size() - 1));
    return d;
}

std::string format000(double v)
{
    const double r = std::round(v); // half away from zero, like .NET's custom formats
    if (!std::isfinite(r))
        return "000";
    const auto n = static_cast<long long>(r);
    std::string digits = std::to_string(n < 0 ? -n : n);
    if (digits.size() < 3)
        digits.insert(0, 3 - digits.size(), '0');
    return n < 0 ? "-" + digits : digits;
}

std::vector<Message> winTestTracking(std::string_view server_name, double az_deg)
{
    return {Message{.id = MessageId::SetAzimuth,
                    .src = std::string(server_name),
                    .dst = {},
                    .data = "AUTO",
                    .extra = " 00 " + format000(az_deg)}};
}

std::vector<Message> airScoutTracking(std::string_view server_name, double az_deg, double el_deg)
{
    std::vector<Message> m = winTestTracking(server_name, az_deg);
    m.push_back(Message{.id = MessageId::SetElevation,
                        .src = std::string(server_name),
                        .dst = {},
                        .data = "AUTO",
                        .extra = " 00 " + format000(el_deg)});
    m.push_back(Message{.id = MessageId::SetAzEl,
                        .src = std::string(server_name),
                        .dst = {},
                        .data = "AUTO",
                        .extra = " 00 " + QByteArray::number(az_deg, 'f', 8).toStdString() + " " +
                                 QByteArray::number(el_deg, 'f', 8).toStdString()});
    return m;
}

} // namespace jetsked::net::wintest
