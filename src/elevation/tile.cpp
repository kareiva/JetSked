// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/elevation/tile.h"

#include <QCoreApplication>
#include <QFile>
#include <QString>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <limits>
#include <utility>
#include <zstd.h>

namespace jetsked::elevation {

namespace {

// Largest tile we accept: GLO-30 is 3600 × 3600; leave room for an edge row and column.
constexpr std::size_t kMaxSamples = std::size_t{3602} * 3602;

constexpr std::array<std::uint32_t, 256> makeCrcTable() noexcept
{
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t i = 0; i < 256; ++i) {
        std::uint32_t c = i;
        for (int k = 0; k < 8; ++k)
            c = (c & 1U) != 0 ? 0xEDB88320U ^ (c >> 1U) : c >> 1U;
        table[i] = c;
    }
    return table;
}
constexpr auto kCrcTable = makeCrcTable();

// Little-endian readers and writers; independent of host byte order.
template <typename T> T readLe(std::span<const std::byte> d, std::size_t off) noexcept
{
    using U = std::make_unsigned_t<std::conditional_t<std::is_floating_point_v<T>, std::uint64_t, T>>;
    U v = 0;
    for (std::size_t i = 0; i < sizeof(U); ++i)
        v |= static_cast<U>(static_cast<U>(std::to_integer<std::uint8_t>(d[off + i])) << (8U * i));
    if constexpr (std::is_floating_point_v<T>)
        return std::bit_cast<T>(v);
    else
        return static_cast<T>(v);
}

template <typename T> void writeLe(std::vector<std::byte> &d, std::size_t off, T value) noexcept
{
    using U = std::make_unsigned_t<std::conditional_t<std::is_floating_point_v<T>, std::uint64_t, T>>;
    U v = 0;
    if constexpr (std::is_floating_point_v<T>)
        v = std::bit_cast<U>(value);
    else
        v = static_cast<U>(value);
    for (std::size_t i = 0; i < sizeof(U); ++i)
        d[off + i] = static_cast<std::byte>((static_cast<std::uint64_t>(v) >> (8U * i)) & 0xFFU);
}

std::vector<std::byte> samplesToBytes(std::span<const std::int16_t> s)
{
    std::vector<std::byte> out(s.size() * 2);
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto u = static_cast<std::uint16_t>(s[i]);
        out[2 * i] = static_cast<std::byte>(u & 0xFFU);
        out[(2 * i) + 1] = static_cast<std::byte>(u >> 8U);
    }
    return out;
}

bool plausibleGeometry(const TileHeader &h) noexcept
{
    const auto finitePositive = [](double v) { return std::isfinite(v) && v > 0.0 && v <= 1.0; };
    return h.rows > 0 && h.cols > 0 && static_cast<std::size_t>(h.rows) * h.cols <= kMaxSamples &&
           h.south >= -90 && h.south <= 89 && h.west >= -180 && h.west <= 179 && finitePositive(h.dlat) &&
           finitePositive(h.dlon) && std::isfinite(h.lat0) && std::isfinite(h.lon0) &&
           std::abs(h.lat0 - (h.south + 1)) <= 1.0 && std::abs(h.lon0 - h.west) <= 1.0;
}

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::elevation", text);
}

} // namespace

TileKey tileKeyFor(const geo::GeoPoint &p) noexcept
{
    const int south = std::clamp(static_cast<int>(std::floor(p.lat_deg)), -90, 89);
    const int west = std::clamp(static_cast<int>(std::floor(p.lon_deg)), -180, 179);
    return {.south = south, .west = west};
}

std::string tileName(TileKey key)
{
    std::array<char, 32> buf{};
    (void)std::snprintf(buf.data(), buf.size(), "%c%02d%c%03d", key.south < 0 ? 'S' : 'N',
                        std::abs(key.south), key.west < 0 ? 'W' : 'E', std::abs(key.west));
    return buf.data();
}

std::string tileRelPath(TileKey key)
{
    const std::string name = tileName(key);
    return name.substr(0, 3) + '/' + name + ".jskt";
}

std::optional<TileKey> parseTileName(std::string_view s) noexcept
{
    if (s.size() != 7 || (s[0] != 'N' && s[0] != 'S') || (s[3] != 'E' && s[3] != 'W'))
        return std::nullopt;
    const auto digits = [&](std::size_t from, std::size_t n) -> std::optional<int> {
        int v = 0;
        for (std::size_t i = from; i < from + n; ++i) {
            if (s[i] < '0' || s[i] > '9')
                return std::nullopt;
            v = (v * 10) + (s[i] - '0');
        }
        return v;
    };
    const auto lat = digits(1, 2);
    const auto lon = digits(4, 3);
    if (!lat || !lon)
        return std::nullopt;
    const int south = s[0] == 'S' ? -*lat : *lat;
    const int west = s[3] == 'W' ? -*lon : *lon;
    if (south < -90 || south > 89 || west < -180 || west > 179)
        return std::nullopt;
    return TileKey{.south = south, .west = west};
}

Tile::Tile(TileHeader header, std::vector<std::int16_t> samples)
    : m_header(header), m_samples(std::move(samples))
{}

std::uint32_t crc32(std::span<const std::byte> data) noexcept
{
    std::uint32_t c = 0xFFFFFFFFU;
    for (const std::byte b : data)
        c = kCrcTable[(c ^ std::to_integer<std::uint32_t>(b)) & 0xFFU] ^ (c >> 8U);
    return c ^ 0xFFFFFFFFU;
}

Result<Tile> decodeTile(std::span<const std::byte> data)
{
    if (data.size() < kTileHeaderSize)
        return fail(tr("elevation tile is truncated"));
    if (data[0] != std::byte{'J'} || data[1] != std::byte{'S'} || data[2] != std::byte{'K'} ||
        data[3] != std::byte{'T'})
        return fail(tr("not a JetSked elevation tile"));
    const auto version = readLe<std::uint16_t>(data, 4);
    if (version != kTileFormatVersion)
        return fail(tr("unsupported elevation tile version %1").arg(version));
    const auto model = model::fromId(readLe<std::uint8_t>(data, 6));
    if (!model)
        return fail(tr("unknown elevation model in tile"));
    const auto flags = readLe<std::uint8_t>(data, 7);

    TileHeader h;
    h.model = *model;
    h.south = readLe<std::int16_t>(data, 8);
    h.west = readLe<std::int16_t>(data, 10);
    h.rows = readLe<std::uint32_t>(data, 12);
    h.cols = readLe<std::uint32_t>(data, 16);
    h.lat0 = readLe<double>(data, 20);
    h.lon0 = readLe<double>(data, 28);
    h.dlat = readLe<double>(data, 36);
    h.dlon = readLe<double>(data, 44);
    h.min = readLe<std::int16_t>(data, 52);
    h.max = readLe<std::int16_t>(data, 54);
    h.crc32 = readLe<std::uint32_t>(data, 56);
    const auto payload = readLe<std::uint32_t>(data, 60);
    if (!plausibleGeometry(h))
        return fail(tr("elevation tile has an invalid grid"));
    if (data.size() - kTileHeaderSize != payload)
        return fail(tr("elevation tile is truncated or has trailing data"));

    const std::size_t count = static_cast<std::size_t>(h.rows) * h.cols;
    std::vector<std::byte> raw(count * 2);
    const std::size_t got =
        ZSTD_decompress(raw.data(), raw.size(), data.subspan(kTileHeaderSize).data(), payload);
    if (ZSTD_isError(got) != 0U)
        return fail(tr("elevation tile is corrupt: %1").arg(QString::fromUtf8(ZSTD_getErrorName(got))));
    if (got != raw.size())
        return fail(tr("elevation tile has the wrong number of samples"));

    std::vector<std::int16_t> samples(count);
    for (std::size_t i = 0; i < count; ++i)
        samples[i] = readLe<std::int16_t>(raw, 2 * i);
    if ((flags & 1U) != 0U) {
        for (std::size_t r = 0; r < h.rows; ++r) {
            std::uint16_t acc = 0;
            for (std::size_t c = 0; c < h.cols; ++c) {
                auto &v = samples[(r * h.cols) + c];
                acc = static_cast<std::uint16_t>(acc + static_cast<std::uint16_t>(v)); // 16-bit wrap-around
                v = static_cast<std::int16_t>(acc);
            }
        }
    }
    if (crc32(samplesToBytes(samples)) != h.crc32)
        return fail(tr("elevation tile failed its CRC check"));
    return Tile(h, std::move(samples));
}

Result<Tile> readTile(const std::filesystem::path &path)
{
    QFile f(QString::fromStdString(path.string()));
    if (!f.open(QIODevice::ReadOnly))
        return fail(tr("cannot open %1: %2").arg(f.fileName(), f.errorString()));
    const QByteArray bytes = f.readAll();
    auto tile =
        decodeTile(std::as_bytes(std::span(bytes.constData(), static_cast<std::size_t>(bytes.size()))));
    if (!tile)
        return fail(QStringLiteral("%1: %2").arg(f.fileName(), tile.error().message));
    return tile;
}

Result<std::vector<std::byte>> encodeTile(TileHeader h, std::span<const std::int16_t> samples, int zstd_level)
{
    if (samples.size() != static_cast<std::size_t>(h.rows) * h.cols || !plausibleGeometry(h))
        return fail(tr("invalid elevation tile geometry"));

    std::int16_t lo = std::numeric_limits<std::int16_t>::max();
    std::int16_t hi = std::numeric_limits<std::int16_t>::min();
    for (const std::int16_t v : samples) {
        if (v == kNoData)
            continue;
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    const bool any = lo <= hi;
    h.min = any ? lo : kNoData;
    h.max = any ? hi : kNoData;
    h.crc32 = crc32(samplesToBytes(samples));

    std::vector<std::int16_t> delta(samples.begin(), samples.end());
    for (std::size_t r = 0; r < h.rows; ++r) {
        for (std::size_t c = h.cols - 1; c > 0; --c) {
            const std::size_t i = (r * h.cols) + c;
            delta[i] = static_cast<std::int16_t>(static_cast<std::uint16_t>(samples[i]) -
                                                 static_cast<std::uint16_t>(samples[i - 1]));
        }
    }
    const std::vector<std::byte> raw = samplesToBytes(delta);
    std::vector<std::byte> out(kTileHeaderSize + ZSTD_compressBound(raw.size()));
    const std::size_t n = ZSTD_compress(out.data() + kTileHeaderSize, out.size() - kTileHeaderSize,
                                        raw.data(), raw.size(), zstd_level);
    if (ZSTD_isError(n) != 0U)
        return fail(tr("zstd compression failed: %1").arg(QString::fromUtf8(ZSTD_getErrorName(n))));
    out.resize(kTileHeaderSize + n);

    out[0] = std::byte{'J'};
    out[1] = std::byte{'S'};
    out[2] = std::byte{'K'};
    out[3] = std::byte{'T'};
    writeLe<std::uint16_t>(out, 4, kTileFormatVersion);
    writeLe<std::uint8_t>(out, 6, static_cast<std::uint8_t>(h.model));
    writeLe<std::uint8_t>(out, 7, 1); // row-delta encoded
    writeLe(out, 8, h.south);
    writeLe(out, 10, h.west);
    writeLe(out, 12, h.rows);
    writeLe(out, 16, h.cols);
    writeLe(out, 20, h.lat0);
    writeLe(out, 28, h.lon0);
    writeLe(out, 36, h.dlat);
    writeLe(out, 44, h.dlon);
    writeLe(out, 52, h.min);
    writeLe(out, 54, h.max);
    writeLe(out, 56, h.crc32);
    writeLe(out, 60, static_cast<std::uint32_t>(n));
    return out;
}

} // namespace jetsked::elevation
