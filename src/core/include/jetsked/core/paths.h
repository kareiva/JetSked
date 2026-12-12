// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <QString>

namespace jetsked {

/// Where JetSked keeps its files (AGENTS.md §2, "Linux conventions").
///
/// Normal mode follows the XDG base directory spec, each with a `jetsked`
/// sub-directory. Portable mode puts everything under one root; it is used by
/// tests and by `--portable DIR`, and is also selected by the environment
/// variable JETSKED_HOME.
struct Paths {
    QString config; ///< settings: jetsked.ini
    QString data;   ///< databases and elevation tiles
    QString cache;  ///< map tiles, downloads
    QString state;  ///< logs

    /// JETSKED_HOME if set, otherwise XDG_{CONFIG,DATA,CACHE,STATE}_HOME
    /// (falling back to ~/.config, ~/.local/share, ~/.cache, ~/.local/state).
    [[nodiscard]] static Paths resolve();

    /// All four directories under `root`: root/config, root/data, root/cache, root/state.
    [[nodiscard]] static Paths portable(const QString &root);

    [[nodiscard]] QString settingsFile() const;
    [[nodiscard]] QString logDirectory() const;

    /// Creates any missing directory. Returns false if one could not be created.
    [[nodiscard]] bool ensureExist() const;
};

} // namespace jetsked
