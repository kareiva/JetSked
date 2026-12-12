// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <QStringList>
#include <QTextStream>

namespace jetsked::cli {

/// Exit codes shared by all subcommands.
inline constexpr int kExitOk = 0;
inline constexpr int kExitUsage = 2;
/// Data is missing or a download failed.
inline constexpr int kExitData = 4;

/// `loc LOCATOR` prints the locator's centre and bounds;
/// `loc LAT LON [PAIRS]` (or `loc LAT,LON`) prints the locator of a position.
int runLoc(const QStringList &args, QTextStream &out, QTextStream &err);

/// `qrb FROM TO`: distance and bearings between two locators or LAT,LON positions.
int runQrb(const QStringList &args, QTextStream &out, QTextStream &err);

/// `elevation fetch --bbox S,W,N,E` downloads tiles from the mirror;
/// `elevation at LAT LON` prints the elevation there. Both take `--model` and
/// `--mirror`; the defaults come from the settings file.
int runElevation(const QStringList &args, QTextStream &out, QTextStream &err);

} // namespace jetsked::cli
