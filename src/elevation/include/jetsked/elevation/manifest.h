// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// manifest.json and index.json of the elevation mirror (docs/elevation-format.md).

#include "jetsked/core/result.h"
#include "jetsked/elevation/model.h"
#include "jetsked/elevation/tile.h"

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace jetsked::elevation {

struct ManifestTile {
    std::string path; ///< "N54/N54E025.jskt", always tileRelPath(key)
    std::uint64_t bytes = 0;
    std::string sha256; ///< 64 lower-case hex digits
    std::int16_t min = 0;
    std::int16_t max = 0;

    bool operator==(const ManifestTile &) const = default;
};

struct Manifest {
    Model model = Model::Globe;
    int resolution_arcsec = 0;
    QString source;
    QString generated;
    std::map<TileKey, ManifestTile> tiles;
};

/// Parse a model's manifest.json. Rejects other formats and versions, unknown
/// models and any tile whose path is not the canonical tileRelPath() of its
/// name: the path comes from the network and becomes a local file name.
[[nodiscard]] Result<Manifest> parseManifest(const QByteArray &json);

struct IndexModel {
    Model model = Model::Globe;
    QString manifest; ///< "glo90/manifest.json"
    std::uint64_t tiles = 0;
    std::uint64_t bytes = 0;
};

struct MirrorIndex {
    QString generated;
    QString notice; ///< "NOTICE.txt"
    std::vector<IndexModel> models;
};

/// Parse the mirror's index.json. Models this client does not know are skipped.
[[nodiscard]] Result<MirrorIndex> parseIndex(const QByteArray &json);

struct ManifestDiff {
    std::vector<TileKey> fetch;  ///< new tiles, or tiles whose sha256 changed
    std::vector<TileKey> remove; ///< tiles no longer in the manifest
};

/// What to download and delete to go from \p old_manifest to \p new_manifest.
[[nodiscard]] ManifestDiff diffManifests(const Manifest &old_manifest, const Manifest &new_manifest);

} // namespace jetsked::elevation
