// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Cache of computed propagation paths and horizons, one SQLite database per
// elevation model: $XDG_DATA_HOME/jetsked/propagation/<model>.db3. Tables and
// columns follow upstream (ScoutBase.Propagation/PropagationDatabase.cs);
// upstream caches are not imported (deviation D7).

#include "jetsked/core/database.h"
#include "jetsked/core/result.h"
#include "jetsked/elevation/model.h"
#include "jetsked/propagation/propagation_path.h"

#include <QByteArray>
#include <QString>

#include <chrono>
#include <cstdint>
#include <optional>

namespace jetsked::propagation {

/// The cache file of \p model below the data directory \p data_dir.
[[nodiscard]] QString cacheFile(const QString &data_dir, elevation::Model model);

/// Key of a horizon: station position and height, horizon radius and the
/// propagation settings.
struct HorizonKey {
    geo::GeoPoint position;
    double h_m = 0.0;
    double dist_km = 0.0;
    double qrg_ghz = 0.0;
    double radius_km = 0.0;
    double f1_clearance = 0.0;
    double step_m = 0.0;
};

/// Opened per thread (Qt SQL connections must not cross threads).
class PropagationCache {
public:
    [[nodiscard]] static Result<PropagationCache> open(const QString &file);

    struct CachedPath {
        EpsilonMin eps;
        std::chrono::sys_seconds last_updated;
    };

    /// Exact-key lookup, as upstream (PropagationPathFind).
    [[nodiscard]] Result<std::optional<CachedPath>> findPath(const PropagationPath::Endpoints &ends,
                                                             const PropagationPath::Settings &settings) const;

    /// Insert, or update when \p last_updated is newer than the stored row
    /// (PropagationPathInsertOrUpdateIfNewer). Invalid paths are not stored.
    [[nodiscard]] Result<void> storePath(const PropagationPath &path, std::chrono::sys_seconds last_updated);

    /// Raw horizon BLOB. Its encoding is defined by the horizon port.
    [[nodiscard]] Result<std::optional<QByteArray>> findHorizon(const HorizonKey &key) const;
    [[nodiscard]] Result<void> storeHorizon(const HorizonKey &key, const QByteArray &blob,
                                            std::chrono::sys_seconds last_updated);

    [[nodiscard]] Result<std::int64_t> pathCount() const;

    [[nodiscard]] const Database &database() const noexcept { return m_db; }

private:
    explicit PropagationCache(Database db);
    Database m_db;
};

} // namespace jetsked::propagation
