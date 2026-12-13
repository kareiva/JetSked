// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include "jetsked/core/result.h"

#include <QString>

namespace jetsked {

/// Typed application settings, stored as INI via QSettings.
///
/// There is deliberately no global instance (unlike upstream's
/// Properties.Settings.Default): pass a Settings object to whoever needs it.
/// Fields are added as features arrive. Secrets never go here; they go to the
/// keyring (AGENTS.md §5).
/// JetSked's own elevation mirror (docs/elevation-format.md).
inline constexpr QLatin1StringView kDefaultElevationMirrorUrl{"https://qrz.lt/ly2en/elevation/v1/"};

/// Elevation model used when nothing else is configured.
inline constexpr QLatin1StringView kDefaultElevationModel{"glo90"};

struct Settings {
    /// Schema version of the settings file, for forward migrations.
    static constexpr int kCurrentVersion = 1;
    int version = kCurrentVersion;

    /// [elevation] mirror: base URL of index.json; always https and ending in "/".
    /// An invalid or non-https value in the file falls back to the default.
    QString elevation_mirror_url = kDefaultElevationMirrorUrl;
    /// [elevation] model: "globe", "glo90" or "glo30".
    QString elevation_model = kDefaultElevationModel;
    /// [path] best_case_elevation: a station known only by its locator is
    /// placed on the highest point of its 6-character square
    /// (upstream Path_BestCaseElevation, default on).
    bool best_case_elevation = true;

    /// Reads `file`. A missing file yields defaults. Fails on unreadable files
    /// or a newer, unknown schema version.
    [[nodiscard]] static Result<Settings> load(const QString &file);

    /// Writes all fields to `file`, creating the directory if needed.
    [[nodiscard]] Result<void> save(const QString &file) const;

    bool operator==(const Settings &) const = default;
};

} // namespace jetsked
