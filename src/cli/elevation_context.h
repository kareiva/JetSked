// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Shared by the jetsked-cli subcommands that read elevation data
// (elevation, path, horizon).

#include "jetsked/core/settings.h"
#include "jetsked/elevation/model.h"
#include "jetsked/elevation/tile_store.h"

#include <QStringList>
#include <QTextStream>

#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

namespace jetsked::cli {

struct Common {
    Settings settings;
    std::filesystem::path root; ///< .../jetsked/elevation
    elevation::Model model = elevation::Model::Glo90;
    QStringList rest; ///< arguments left after the shared options
};

/// Parse --model and --mirror and load the settings. nullopt: an error was printed.
std::optional<Common> common(const QStringList &args, QTextStream &err);

/// A number in the C locale.
std::optional<double> number(const QString &s);

/// The stores of the selected model and its fallback, read from the local
/// manifests. nullopt: the selected model has no data yet (an error was printed).
struct Sources {
    std::vector<std::unique_ptr<elevation::TileStore>> stores;
    std::unique_ptr<elevation::ElevationSource> source;
};

std::optional<Sources> openSources(const Common &c, QTextStream &err);

} // namespace jetsked::cli
