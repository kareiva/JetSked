// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The DX history: the DX stations the user entered, newest first, as in the
// table of upstream's V1.3.0.7 main window. A plain value class, not
// thread-safe; the main window owns it and stores it in Settings::dx_history.

#include "jetsked/core/settings.h"

#include <QDateTime>
#include <QString>

#include <cstddef>
#include <optional>
#include <vector>

namespace jetsked::appcore {

class DxHistory {
public:
    explicit DxHistory(std::vector<DxHistoryEntry> entries = {},
                       std::size_t max_entries = Settings::kDxHistoryMax);

    [[nodiscard]] const std::vector<DxHistoryEntry> &entries() const noexcept { return m_entries; }

    /// Put (call, locator) on top with \p band and \p when (stored as UTC).
    /// An entry with the same call and locator is moved up and updated
    /// instead of repeated; the oldest entries beyond the maximum are
    /// dropped. Returns false, changing nothing, if the call or locator is
    /// invalid, the band unknown or the time invalid.
    bool record(const QString &call, const QString &loc, const QString &band, const QDateTime &when);

    /// Index of (call, locator), compared as record() stores them.
    [[nodiscard]] std::optional<std::size_t> indexOf(const QString &call, const QString &loc) const;

    /// Remove the entry at \p index; false if there is none.
    bool remove(std::size_t index);

    /// Distance in km from \p my_loc to the entry's locator centre, or
    /// nothing if \p my_loc is not a valid locator.
    [[nodiscard]] static std::optional<double> distanceKm(const QString &my_loc, const DxHistoryEntry &entry);

private:
    std::vector<DxHistoryEntry> m_entries;
    std::size_t m_max;
};

} // namespace jetsked::appcore
