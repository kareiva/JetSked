// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include "jetsked/core/geo.h"

#include <QStringList>
#include <QTextStream>

#include <optional>

namespace jetsked::cli {

/// Exit codes shared by all subcommands.
inline constexpr int kExitOk = 0;
inline constexpr int kExitUsage = 2;
/// Data is missing or a download failed.
inline constexpr int kExitData = 4;

/// A position given as a Maidenhead locator ("JO50vs", its centre) or as
/// "LAT,LON" in decimal degrees (C locale). nullopt if invalid.
std::optional<geo::GeoPoint> parsePoint(const QString &text);

/// `loc LOCATOR` prints the locator's centre and bounds;
/// `loc LAT LON [PAIRS]` (or `loc LAT,LON`) prints the locator of a position.
int runLoc(const QStringList &args, QTextStream &out, QTextStream &err);

/// `qrb FROM TO`: distance and bearings between two locators or LAT,LON positions.
int runQrb(const QStringList &args, QTextStream &out, QTextStream &err);

/// `elevation fetch --bbox S,W,N,E` downloads tiles from the mirror;
/// `elevation at LAT LON` prints the elevation there;
/// `elevation path --my POS --dx POS [--format text|csv|json]` prints the
/// terrain profile between two stations. All take `--model` and `--mirror`;
/// the defaults come from the settings file.
int runElevation(const QStringList &args, QTextStream &out, QTextStream &err);

/// `path --my POS --dx POS --band BAND`: eps min of both stations and the
/// min_H profile (lowest aircraft altitude both see) every kilometre.
int runPath(const QStringList &args, QTextStream &out, QTextStream &err);

/// `horizon --loc POS --band BAND`: the radio horizon for each whole degree.
int runHorizon(const QStringList &args, QTextStream &out, QTextStream &err);

/// `nearest --my POS --dx POS --band BAND --feed readsb=URL`: planes that can
/// reflect between the stations, with potential and minutes to the crossing.
int runNearest(const QStringList &args, QTextStream &out, QTextStream &err);

/// `station set|get|list|delete`: the local station and QRV database.
int runStation(const QStringList &args, QTextStream &out, QTextStream &err);

/// `aircraft lookup|type|airline|airport CODE`: the aircraft reference data;
/// `aircraft fetch-tar1090db [--url URL]`: the opt-in tar1090-db download.
int runAircraft(const QStringList &args, QTextStream &out, QTextStream &err);

/// jetsked-cli server: Win-Test UDP server mode.
int runServer(const QStringList &args, QTextStream &out, QTextStream &err);

} // namespace jetsked::cli
