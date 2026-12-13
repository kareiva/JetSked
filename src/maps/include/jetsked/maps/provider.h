// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// Tile providers and their usage rules (docs/map-providers.md, decided
// 2026-12-12): OSM by default, OpenTopoMap second, key-based providers only
// with the user's own key (kept in the keyring, never in the settings or
// logs), and a user-defined URL template for self-hosted servers.

#include <QString>

#include <cstdint>
#include <optional>
#include <vector>

namespace jetsked::maps {

/// Stored in the tile cache's Type column. Never reuse a number.
enum class ProviderId : std::uint8_t {
    Osm = 1,
    OpenTopoMap = 2,
    ThunderforestLandscape = 3,
    ThunderforestOutdoors = 4,
    Custom = 100,
};

struct TileProvider {
    ProviderId id = ProviderId::Osm;
    QString key;  ///< settings key: "osm", "opentopomap", ...
    QString name; ///< shown to the user
    /// {z}, {x}, {y}; optional {s} (one of subdomains) and {apikey}.
    QString url_template;
    QString subdomains; ///< e.g. "abc"; empty: no {s}
    int max_zoom = 19;
    bool needs_api_key = false;
    QString attribution;     ///< plain text, always drawn on the map
    QString attribution_url; ///< opened when the attribution is clicked
    /// The provider allows only the viewed area plus a small look-ahead
    /// (no bulk or offline prefetch). True for every built-in provider.
    bool viewport_only = true;
};

/// The built-in providers, OSM first.
[[nodiscard]] const std::vector<TileProvider> &builtinProviders();
/// A built-in provider by settings key.
[[nodiscard]] std::optional<TileProvider> providerByKey(const QString &key);

/// A user-defined provider (self-hosted tile server). nullopt if the template
/// lacks {z}, {x} or {y} or is not an http(s) URL.
[[nodiscard]] std::optional<TileProvider> customProvider(const QString &url_template,
                                                         const QString &attribution, int max_zoom = 19);

/// The URL of one tile. \p api_key is substituted for {apikey}; never log the
/// result for a provider that needs a key.
[[nodiscard]] QString tileUrl(const TileProvider &p, int zoom, int x, int y, const QString &api_key = {});

/// The User-Agent for tile requests (required by the OSM tile policy):
/// "JetSked/<version> (+https://github.com/kareiva/JetSked)".
[[nodiscard]] QByteArray tileUserAgent();

} // namespace jetsked::maps
