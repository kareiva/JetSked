// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Golden-value support (AGENTS.md §6). Golden files live in
// tests/data/golden/<name>.json and hold values captured from upstream AirScout:
//
//   { "source": "AirScout V1.4.5.1 under Mono, captured by <who> on <date>",
//     "function": "ScoutBase.Core/Propagation.cs:EpsilonFromHeights",
//     "cases": [ { "in": {...}, "out": {...} }, ... ] }

#include "jetsked/core/result.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include <cmath>

namespace jetsked::test {

/// Absolute path of a file under tests/data/.
[[nodiscard]] QString dataPath(const QString &relative);

/// Loads tests/data/golden/<name>.json and validates its top-level shape.
[[nodiscard]] Result<QJsonObject> loadGolden(const QString &name);

/// The default tolerances: ±1e-6 relative for values, ±1 m for heights.
inline constexpr double kRelTolerance = 1e-6;
inline constexpr double kHeightToleranceM = 1.0;

/// |actual - expected| <= rel * max(|expected|, tiny); exact for expected == 0.
[[nodiscard]] inline bool closeRel(double actual, double expected, double rel = kRelTolerance)
{
    if (std::isnan(expected))
        return std::isnan(actual);
    if (expected == 0.0)
        return std::abs(actual) <= rel;
    return std::abs(actual - expected) <= rel * std::abs(expected);
}

[[nodiscard]] inline bool closeHeight(double actual_m, double expected_m)
{
    return std::abs(actual_m - expected_m) <= kHeightToleranceM;
}

} // namespace jetsked::test
