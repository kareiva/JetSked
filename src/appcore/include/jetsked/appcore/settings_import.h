// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// One-time import of upstream AirScout settings (deviation D2):
// - Windows: the .NET user.config XML (section AirScout.Properties.Settings);
// - Mono: AirScout.Properties.Settings.json, written by MapDlg.cs:
//   SaveSettingsToJSON as an object of setting name → JSON-encoded value;
// - the OpenSky plugin's XML .cfg file (OAuth2 client).
//
// Only settings JetSked has are taken; everything else (window layout,
// Windows paths, airscout.eu URLs, the instance and device IDs) is ignored.
// Secrets are never put into Settings: they come back in
// ImportResult::secrets, keyed like the GUI's keyring entries, for the
// caller to store with QtKeychain (AGENTS.md §5). The Thunderforest key
// that upstream shipped as a default is dropped (docs/map-providers.md:
// only the user's own key; deviation D55).
//
// Pure functions on file contents; reading the files is the caller's job.

#include "jetsked/appcore/plane_controller.h"
#include "jetsked/appcore/watchlist.h"
#include "jetsked/core/band.h"
#include "jetsked/core/geo.h"
#include "jetsked/core/result.h"
#include "jetsked/core/settings.h"

#include <QByteArrayView>
#include <QString>
#include <QStringList>

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace jetsked::appcore {

/// Keyring keys, the same as jetsked::gui::secret_keys.
inline constexpr QLatin1StringView kImportThunderforestKey{"map/thunderforest_api_key"};
inline constexpr QLatin1StringView kImportOpenSkySecret{"planefeeds/opensky/client_secret"};

/// What an upstream settings file held. Fields not in the file keep the
/// defaults given here (upstream's defaults); Settings fields keep \p base.
struct ImportResult {
    Settings settings; ///< ElevationModel, Path_BestCaseElevation, Server_Name, Server_Port, Webserver_Port

    // Proposed Settings fields (not in jetsked::Settings yet):
    std::string my_call;                      ///< MyCall
    std::optional<geo::GeoPoint> my_position; ///< MyLat/MyLon, if valid
    std::string dx_call;                      ///< DXCall
    std::optional<geo::GeoPoint> dx_position; ///< DXLat/DXLon, if valid
    std::optional<Band> band;                 ///< Band
    std::vector<std::string> my_calls;        ///< MyCalls (recent own calls)
    double path_max_length_km = 1000.0;       ///< Path_MaxLength
    /// Planes_Filter_Min_Alt, Planes_Filter_Min_Category,
    /// Planes_Filter_Max_Circumcircle, Planes_MaxAlt, Planes_MaxDelta,
    /// Planes_Position_TTL, Alarm_Activate, Alarm_Distance.
    PlaneOptions planes;
    std::vector<WatchlistItem> watchlist;   ///< Watchlist
    std::size_t watchlist_max_count = 1000; ///< Watchlist_MaxCount
    bool watchlist_sync_with_kst = false;   ///< Watchlist_SyncWithKST
    bool watchlist_activated = true;        ///< Watchlist_Activated
    std::string opensky_client_id;          ///< OAuthClientID of the OpenSky plugin (not secret)

    /// Keyring key → secret. Never log the values.
    std::map<QString, QString> secrets;
    /// Upstream setting names that were taken.
    QStringList imported;
    /// Values that were present but unusable (name and reason, never the value).
    QStringList warnings;
};

/// Parse a .NET user.config. Fails if it is not XML or has no
/// AirScout.Properties.Settings section.
[[nodiscard]] Result<ImportResult> importUserConfig(QByteArrayView xml, const Settings &base = {});

/// Parse Mono's AirScout.Properties.Settings.json. Fails if it is not a JSON object.
[[nodiscard]] Result<ImportResult> importMonoJson(QByteArrayView json, const Settings &base = {});

/// Add the OpenSky plugin's .cfg (XML <OpenSkySettings>) to \p into: the
/// client ID and the client secret.
[[nodiscard]] Result<void> importOpenSkyConfig(QByteArrayView xml, ImportResult &into);

} // namespace jetsked::appcore
