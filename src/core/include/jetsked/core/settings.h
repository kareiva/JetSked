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
struct Settings {
    /// Schema version of the settings file, for forward migrations.
    static constexpr int kCurrentVersion = 1;
    int version = kCurrentVersion;

    /// Reads `file`. A missing file yields defaults. Fails on unreadable files
    /// or a newer, unknown schema version.
    [[nodiscard]] static Result<Settings> load(const QString &file);

    /// Writes all fields to `file`, creating the directory if needed.
    [[nodiscard]] Result<void> save(const QString &file) const;

    bool operator==(const Settings &) const = default;
};

} // namespace jetsked
