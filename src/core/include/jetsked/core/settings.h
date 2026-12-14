// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include "jetsked/core/geo.h"
#include "jetsked/core/result.h"

#include <QDateTime>
#include <QString>
#include <QStringList>

#include <cstddef>
#include <optional>
#include <vector>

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

/// One DX station the user worked with (upstream's V1.3.0.7 DX history).
struct DxHistoryEntry {
    QString call;       ///< upper case, a valid call
    QString loc;        ///< a valid locator, pairs upper case and subsquares lower
    QString band;       ///< upstream enum name ("B144M")
    QDateTime time_utc; ///< when it was last entered, UTC
    bool operator==(const DxHistoryEntry &) const = default;
};

struct Settings {
    /// Schema version of the settings file, for forward migrations.
    static constexpr int kCurrentVersion = 1;
    int version = kCurrentVersion;

    /// [elevation] mirror: base URL of index.json; always https and ending in "/".
    /// An invalid or non-https value in the file falls back to the default.
    QString elevation_mirror_url = kDefaultElevationMirrorUrl;
    /// [elevation] model: "globe", "glo90" or "glo30".
    QString elevation_model = kDefaultElevationModel;
    /// [elevation] pending_area: an elevation download that has not finished
    /// yet (the app was closed); resumed in the background on the next start.
    std::optional<geo::GeoRect> elevation_pending_area;

    /// [path] best_case_elevation: a station known only by its locator is
    /// placed on the highest point of its 6-character square
    /// (upstream Path_BestCaseElevation, default on).
    bool best_case_elevation = true;

    /// [server] name: the station name this server answers to in Win-Test
    /// UDP frames (upstream Server_Name). 1–16 printable ASCII characters
    /// without spaces or quotes; anything else falls back to the default.
    QString server_name = QStringLiteral("AS");
    /// [server] udp_port: Win-Test UDP port, listened on and broadcast to
    /// (upstream Server_Port).
    quint16 server_udp_port = 9872;
    /// [server] web_address: address the built-in web server binds to.
    /// Upstream bound to every interface ("+"); JetSked defaults to loopback.
    QString web_address = QStringLiteral("127.0.0.1");
    /// [server] web_port (upstream Webserver_Port).
    quint16 web_port = 9880;

    /// [station] my_call / my_loc: own station (upstream MyCall, MyLat/MyLon
    /// as a locator). Empty until the first-run wizard or the user sets them;
    /// invalid values in the file are ignored.
    QString my_call;
    QString my_loc;
    /// [station] dx_call / dx_loc: the DX station of the shown path.
    QString dx_call;
    QString dx_loc;
    /// [station] band: upstream enum name ("B144M"), as on the wire.
    QString band = QStringLiteral("B144M");

    /// Longest DX history kept.
    static constexpr std::size_t kDxHistoryMax = 100;
    /// [history] dx: the DX stations entered, newest first, one per
    /// (call, locator), at most kDxHistoryMax. Times are written as UTC
    /// ISO-8601; invalid entries in the file are dropped.
    std::vector<DxHistoryEntry> dx_history;

    /// [map] provider: maps::TileProvider key ("osm", "opentopomap", ...).
    QString map_provider = QStringLiteral("osm");

    /// [planes] feed_url: the user's own readsb/dump1090/tar1090 receiver
    /// (http or https); empty: none configured.
    QString feed_url;
    /// [planes] feeds: the switched-on plane feeds, by key: "receiver"
    /// (feed_url), "adsblol", "opensky". Their planes are combined. None by
    /// default (no automatic network use); a settings file from before this
    /// key with a feed_url gets {"receiver"}.
    QStringList feeds_enabled;
    /// [planes] opensky_client_id: the user's OpenSky API client; its secret
    /// is in the keyring (secret_keys::kOpenSkyClientSecret).
    QString opensky_client_id;
    /// [planes] opensky_radius_km: OpenSky asks for the box around my
    /// station with this radius and drops planes farther away (50–1000).
    int opensky_radius_km = 250;
    /// [planes] opensky_interval_s: seconds between OpenSky requests (90–3600).
    int opensky_interval_s = 120;
    /// [planes] accepted_terms: DisclaimerAcceptance keys ("name/version")
    /// of the feed terms the user accepted (upstream DisclaimerAccepted).
    QStringList accepted_terms;
    /// [planes] max_alt_m: highest useful plane altitude (upstream Planes_MaxAlt).
    double planes_max_alt_m = 12'200.0;

    /// [chat] kst_call: the ON4KST login call; empty: my_call. The password
    /// is in the keyring (gui::secret_keys::kKstPassword).
    QString kst_call;
    /// [chat] kst_host / kst_port: the ON4KST server's machine interface.
    QString kst_host = QStringLiteral("www.on4kst.org");
    /// [chat] kst_category: the ON4KST chat room, 1–12 (2: 144/432 MHz).
    int kst_category = 2;
    quint16 kst_port = 23001;

    // (fields ordered to keep the struct free of padding)
    /// [rotator] port / host: hamlib rotctld, used for rotor tracking (the
    /// path tool bar's switch). Connected only while rotor tracking is on.
    quint16 rotator_port = 4533; ///< rotctld's default
    QString rotator_host = QStringLiteral("127.0.0.1");
    /// [rotator] min_angle_deg: a new position is sent only when it differs
    /// from the last one sent by at least this much (0–45°).
    double rotator_min_angle_deg = 5.0;
    /// [rotator] interval_s: a tracked plane's position is sent at most this
    /// often (1–60 s). Selections (a new DX station or plane) go at once.
    int rotator_interval_s = 5;
    /// [rotator] elevation: the rotator turns in elevation too (a tracked
    /// plane's elevation is sent); off: the elevation sent is always 0.
    bool rotator_elevation = false;

    /// [rig] port / host: hamlib rigctld, for the Doppler correction (not
    /// used yet).
    quint16 rig_port = 4532; ///< rigctld's default
    QString rig_host = QStringLiteral("127.0.0.1");

    /// Reads `file`. A missing file yields defaults. Fails on unreadable files
    /// or a newer, unknown schema version.
    [[nodiscard]] static Result<Settings> load(const QString &file);

    /// Writes all fields to `file`, creating the directory if needed.
    [[nodiscard]] Result<void> save(const QString &file) const;

    bool operator==(const Settings &) const = default;
};

} // namespace jetsked
