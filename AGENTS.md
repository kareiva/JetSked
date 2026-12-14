# AGENTS.md — JetSked

JetSked is a **complete native Linux rewrite of AirScout** (aircraft-scatter
propagation prediction for VHF/UHF/SHF amateur radio, by DL2ALF). There is **no
Mono, no .NET, no WinForms, no Wine** anywhere in the build or runtime.

`AirScout/` is a **git submodule** that holds the upstream C# source
(`https://github.com/dl2alf/AirScout`, pinned at V1.4.5.1). It is **read-only
reference material**:

- Never edit it, never build it, never link to it.
- Never bump the submodule pointer without the maintainer's agreement.

All new code lives outside it (see "Repository layout").

**Naming.** The project name is **JetSked**; identifiers, paths, binaries,
packages and UI text all use `jetsked`/`JetSked`. Use the name "AirScout"
**only when referring to the upstream project**: licence credit, `NOTICE`,
upstream file paths, port-origin comments, and statements of compatibility
with AirScout data or protocols. Never use it as a name for anything of ours.

**Hosting.** The repository lives on GitHub, and CI is GitHub Actions
(`.github/workflows/`).

**Project decisions (settled by the maintainer; do not change them):**

| Topic | Decision |
|---|---|
| Copyright line | `Copyright (C) 2026 The JetSked contributors` in every source file, next to the SPDX line. |
| Contributions | DCO sign-off (`Signed-off-by:`) is required on every commit. Humans make the commits. |
| Application ID | `io.github.kareiva.JetSked`. Use it for the `.desktop` file, AppStream metainfo, Flatpak and the D-Bus name. |
| Package / binary name | `jetsked` (GUI) and `jetsked-cli`. |
| Versioning | SemVer, starting at `0.1.0`. Release tags are `vX.Y.Z`. |
| Artwork | New JetSked artwork, or freely licensed GPL-compatible icons recorded in `THIRD_PARTY.md`. **Never reuse upstream icons or images.** |
| Test framework | Catch2 v3. |
| Charts | Qt Charts. |
| C++ standard | C++23 (GCC ≥ 14, Clang ≥ 19). `std::expected`, not `tl::expected`. |
| Supported distributions | Fedora 44+ and Debian 13 (trixie) only. Ubuntu and Arch are not targets. |
| External services in tests | OpenSky and Thunderforest are **mocked** in tests. Tests never need real credentials. |
| Elevation data | GLOBE → GLOBE slot, Copernicus GLO-90 → SRTM3 slot, Copernicus GLO-30 → SRTM1 slot. JetSked **hosts its own preprocessed copies** in its **own `.jskt` format** (`docs/elevation-format.md`) at `https://qrz.lt/ly2en/elevation/v1/`, built on the host by `tools/elevation/build_tiles.py`. No AirScout elevation data or format is used. ASTER is dropped for now (it may return as optional). See `docs/data-sources.md` §2. |
| Aircraft and airport data | Bundle only public-domain or ODbL data. tar1090-db is an opt-in client-side download. No OpenSky or ADSBx data. See `docs/data-sources.md` §3. |
| Privacy | The rules in `docs/privacy.md` are binding: no automatic phone-home, no fingerprinting, no DX uploads, no upload feature without HTTPS. No station database ships by default. |
| Plane feeds | Per `docs/plane-feeds.md`. Feeds may send the HTTP library's User-Agent, set explicitly and never browser-like. |
| Map | OSM by default, OpenTopoMap second, no pre-seeded cache, no shipped keys. Tiles send the `JetSked/<version>` User-Agent. See `docs/map-providers.md`. |

**Asking the human.** The maintainer handles accounts, credentials and
contacting people. When work actually needs one of them (for example a real
OpenSky login for a manual check), stop and ask; do not work around it.

**Git is human-only.** A human creates every commit, reviews it and pushes it.
Agents never change git state.

- **Allowed (read-only):** `git status`, `git log`, `git show`, `git diff`
  and `git blame`. Use them to understand the history and the current working
  tree.
- **Forbidden:**
  - any command that changes the index, the working tree through git, refs,
    the config or a remote: `add`, `rm`, `mv`, `commit`, `push`, `pull`,
    `fetch`, `checkout`, `switch`, `restore`, `reset`, `stash`, `branch`,
    `tag`, `merge`, `rebase`, `cherry-pick`, `submodule`, `config`;
  - `gh` commands that write anything (PRs, issues, releases, repo settings).
- Agents edit files in the working tree and leave the changes uncommitted.
  When the work is done, tell the human which files changed and what to
  review.

---

## 1. Licensing (read this first)

Source: `AirScout/LICENSE` (2793 lines, last revised 2021-04-14). Its key facts:

| Upstream component | Licence | What JetSked does |
|---|---|---|
| AirScout.exe and all `AirScout.*`, `ScoutBase.*`, `AirScoutPlaneServer`, `RainScout*`, tools | **GPL-3.0**, © 2020 DL2ALF | We port its logic, so JetSked is a derivative work and **must be GPL-3.0**. |
| LibADSB (port of openskynetwork/java-adsb) | GPL-3.0 | Porting it is fine. |
| SerializableGenerics | GPL-3.0 | Not needed. Do not port. |
| GMap.NET (Great Maps) | MIT | Replace it with our own slippy-map widget. Keep attribution if we copy any code. |
| OxyPlot | MIT | Replace it with Qt Charts. |
| Newtonsoft.Json | MIT | Replace it with a C++ JSON library. |
| AeroWizard | MIT | Replace it with `QWizard`. |
| DeviceId | MIT | Not needed. |
| BouncyCastle (in some plane-feed plugins) | MIT | Replace it with the system TLS stack (OpenSSL through Qt). |
| Ini-Parser (AirScout.CAT) | MIT | Replace it with `QSettings` or our own parser. |
| SQLite | Public domain | Use the system `libsqlite3` through Qt SQL. |
| **AquaGauge** | **CPOL 1.02** | **Do not port or copy.** The FSF considers CPOL GPL-incompatible. Write the gauge widget from scratch. |
| **CubicSpline** | **CPOL 1.02** | **Do not port or copy.** Implement a natural cubic spline from a textbook, or use GSL (GPL). |
| **DotNetZip (Ionic.Zip)** | **Ms-PL** | **Do not port or copy.** Ms-PL is GPL-incompatible. Use libzip or minizip-ng (zlib licence). |
| **HtmlAgilityPack** | **Ms-PL** | **Do not port or copy.** If HTML scraping is needed, use lexbor (Apache-2.0) or QtXml on cleaned input. |
| **OrbitTools (Zeptomoby)** | **Non-commercial only** | **Do not port or copy.** It is GPL-incompatible. Upstream only has `using Zeptomoby.OrbitTools` in `MapDlg.cs` and `Webserver.cs`; no real use was found. If sun/moon or SGP4 maths is ever needed, write it from public-domain papers (Vallado, Meeus). |
| NDDE (Windows DDE) | — | Windows-only. Drop it. |
| HamLibSharp | wraps hamlib (LGPL-2.1+) | Link **hamlib** directly. LGPL is compatible with GPL-3.0. |
| OmniRig | Windows COM | Drop it. Use hamlib or `rigctld` instead. |
| `CATCheck/Rigs/*.ini` (OmniRig rig definitions by third-party authors) | Unclear | Do not ship them. Hamlib covers the same rigs. |

Rules:

1. JetSked is **GPL-3.0-only**. Put `SPDX-License-Identifier: GPL-3.0-only`
   at the top of every source file. Do not use the "or later" variant. Upstream
   `LICENSE` says "Version 3", and most upstream files have no header, so
   "only" is the safe choice for the combined work. This is the maintainer's
   decision; do not change it. Add a top-level `COPYING` (GPL-3.0 text) and a `NOTICE` that
   credits DL2ALF / AirScout as the original work. Per GPL §5a, also state that
   this is a modified, rewritten version.
2. **Never translate code line-by-line from a CPOL, Ms-PL or OrbitTools
   directory.** Do not even open those directories for implementation ideas:
   `AquaGauge/`, `CubicSpline/`, `DotNetZip/`, `HtmlAgilityPack`, `OrbitTools/`.
3. Every new third-party dependency must be GPL-3.0-compatible (MIT, BSD,
   zlib, Apache-2.0, LGPL, GPL-2.0-or-later, GPL-3.0, or public domain). Record
   each one in `THIRD_PARTY.md` with its licence.
4. Data is not code, but its terms still apply:
   - GLOBE is public US Government data. Copernicus DEM needs its verbatim
     notices (`docs/data-sources.md` §2). SRTM and ASTER, if ever used, need
     their NASA citations.
   - Map tiles follow the provider's tile usage policy (OSM, OpenTopoMap,
     Thunderforest with an API key). Always draw the attribution on the map.
   - Plane feeds (OpenSky, ADSB.one, adsb.lol, airplanes.live, VRS, and others)
     have terms of use. Keep upstream's **per-feed disclaimer that the user must
     accept** (`IPlaneFeedPlugin.Disclaimer` / `DisclaimerAccepted`).

---

## 2. Target platform and stack

The stack is decided. Do not switch it without the maintainer's agreement.

- **Language:** C++23 (`CMAKE_CXX_STANDARD 23`, no compiler extensions),
  built with GCC ≥ 14 or Clang ≥ 19 against libstdc++ ≥ 14. These are the
  Debian 13 versions.
- **Build:** CMake ≥ 3.24 with Ninja. Use `FetchContent` only for small
  header-only libraries. Prefer the system packages that Fedora and Debian
  provide.
- **GUI:** Qt 6 (≥ 6.5). Use Widgets for the main application, `QWizard` for
  first run, Qt Charts for the elevation and propagation plots,
  and our own `QWidget`/`QPainter` slippy map. Do not depend on QtWebEngine.
- **Networking:** QtNetwork. Use `QNetworkAccessManager` for HTTP(S) and
  `QUdpSocket`.
- **Built-in web server:** the upstream `HttpListener` becomes
  `QHttpServer` (Qt ≥ 6.4), or cpp-httplib (MIT) as a fallback.
- **Serial port:** QtSerialPort, for GS-232A/B rotators and raw CAT.
- **CAT:** hamlib (`libhamlib`), plus optional network `rigctld`/`rotctld`.
- **Database:** SQLite 3 through QtSql, or the raw C API in hot paths. Use WAL
  mode and one connection per thread.
- **JSON:** QJsonDocument, or nlohmann/json (MIT) where performance matters.
- **Compression:** zlib and libzip. Use **zstd** for binCraft `.zst` feeds.
- **Tests:** Catch2 v3. Use **golden-value tests against upstream
  results** (see §6).
- **Packaging:** install with CMake; ship a Flatpak manifest, an RPM spec and a
  `.deb` via CPack, plus `.desktop` and AppStream metainfo files.
- **Plane-feed plugins:** start them as **compiled-in modules behind an
  interface** (§4.4). An optional `dlopen` ABI can come later. Do not use .NET
  MEF semantics.

### Linux conventions (replace upstream's Windows assumptions)

- Config: `$XDG_CONFIG_HOME/jetsked/jetsked.ini` via `QSettings`. Upstream
  used a 2000-line `Settings.settings` and `user.config` XML; the Mono build
  later switched to JSON. Import both formats **once**, as a migration only.
- Data and databases: `$XDG_DATA_HOME/jetsked/` holds `elevation/{globe,glo90,glo30}/` (`.jskt` tiles),
  `stations.db3`, `aircraft.db3`, `positions.db3`, `propagation/<model>.db3`,
  `maps.db3`, `signals.db3`.
- Cache: `$XDG_CACHE_HOME/jetsked/` holds tiles and downloaded zips.
- Logs: write to stderr and an optional file in
  `$XDG_STATE_HOME/jetsked/log/`. Use the `QLoggingCategory` name
  `jetsked.<module>`.
- Never call `netsh`, the registry, `COM` or `DDE`. Never hard-code a `\` path
  separator. Always use `QDir`/`std::filesystem`.
- Parse and format all numbers **with the C locale**. Upstream's number
  handling depended on the user's locale (decimal comma). The CSV export is the one exception: it can use
  the user's locale on request.
- Every on-disk and on-wire timestamp is UTC.

---

## 3. Repository layout (target)

```
JetSked/
├── AGENTS.md            ← this file
├── COPYING  NOTICE  THIRD_PARTY.md  README.md
├── CMakeLists.txt
├── AirScout/            ← upstream C# reference. READ-ONLY. Not built.
├── src/
│   ├── core/            ← no Qt GUI deps: geo, locator, callsign, band, propagation maths
│   ├── elevation/       ← tile DB, path/horizon, model downloader
│   ├── stations/        ← station + QRV DB, updater
│   ├── aircraft/        ← aircraft/type/airline/airport DB, position DB, nearest-plane logic
│   ├── adsb/            ← port of LibADSB (Mode-S decoder)
│   ├── planefeeds/      ← IPlaneFeed + one subdir per feed
│   ├── propagation/     ← propagation path/horizon cache DB
│   ├── cat/             ← hamlib wrapper, rotator tracking (UDP/serial)
│   ├── net/             ← Win-Test/AirScout UDP protocol, web server, updaters
│   ├── maps/            ← tile fetch/cache, slippy map widget
│   ├── signals/         ← signal-level DB
│   ├── app/             ← Qt Widgets UI (main window, dialogs, wizard)
│   └── cli/             ← headless `jetsked-cli` (path calc, horizon, server mode)
├── tools/               ← elevation/build_tiles.py (host-side Python), ports of HorizonGenerator, MapTileGenerator, CATCheck
├── tests/               ← unit and golden tests, fixtures under tests/data/
└── packaging/           ← flatpak, rpm, deb, desktop, metainfo, icons
```

Keep `src/core`, `src/elevation`, `src/propagation` and `src/aircraft` free of
QtWidgets. They must run inside `jetsked-cli` and the tests.

---

## 4. Upstream map: what to port and where it lives

The upstream solution is `AirScout/AirScout.sln`. Line counts below exclude
`*.Designer.cs`.

### 4.1 Port these (GPL-3.0, written by DL2ALF)

| Upstream | Size | Becomes | Notes |
|---|---|---|---|
| `ScoutBase/ScoutBase.Core` (LatLon, MaidenheadLocator, Callsign, Band, Propagation, GeographicalPoint, WCCheck) | ~5k | `src/core` | Pure maths. Port it first and test it heavily. |
| `ScoutBase/ScoutBase.Elevation` | ~3.5k | `src/elevation` | Tile DB, ElevationPath, horizon, LocalObstruction, updater. |
| `ScoutBase/ScoutBase.Propagation` | ~1.5k | `src/propagation` | PropagationPath, PropagationHorizon, cache DB. |
| `ScoutBase/ScoutBase.Stations` | ~2k | `src/stations` | Station + QRV DB, updater. |
| `ScoutBase/ScoutBase.Maps` | ~0.4k | `src/maps` | Tile cache DB, schema compatible with GMap.NET. |
| `ScoutBase/ScoutBase.CAT` | ~4k | `src/cat` | **Replace with hamlib.** Keep only the high-level "Doppler/tracking" behaviour. |
| `ScoutBase/ScoutBase.Data` (legacy GLOBE/SRTM readers) | ~3k | `src/elevation/importers` | Only needed by `tools/`. |
| `AirScout.Core` | 0.8k | `src/core` | PlaneInfo, PlaneCategory, BandSettings, HistSON. |
| `AirScout.Aircrafts` | 4.6k | `src/aircraft` | DB + `GetNearestPlanes` (core business logic). |
| `AirScout.AircraftPositions` | 1.2k | `src/aircraft` | History DB, used for replay. |
| `AirScout.Signals` | 0.5k | `src/signals` | |
| `AirScout.PlaneFeeds` + `.Plugin` + every `AirScout.PlaneFeeds.Plugin.*` | ~13k | `src/planefeeds` | Skip `Template`. |
| `AirScout.CAT` | 3.2k | `src/cat` | Drop OmniRig. |
| `LibADSB` | 2.5k | `src/adsb` | GPL-3.0. Used by the RTL1090/raw feeds. |
| `AirScout/` (main app: MapDlg 9k+, OptionsDlg, Webserver, wizard, ~25 dialogs) | 20k | `src/app`, `src/net` | **Rewrite the UI. Do not transliterate it.** Pull logic out of `MapDlg.cs` into testable classes. |
| `AirScout/wwwroot` | — | `share/jetsked/wwwroot` | Static web UI for the built-in server. Check the licence of every bundled JS file before shipping it. |
| `AirScoutPlaneServer`, `AirScoutViewClient` | ~3.5k | later: `src/cli` server mode | |
| `ElevationTileGenerator`, `HorizonGenerator`, `MapTileGenerator`, `ElevationCoverageMapper` | ~2k | `tools/` | |
| `RainScout*`, `Radars` | ~7k | **out of scope for v1** | Rain scatter. Revisit later. |
| `WinTest`, `WinTestSimulator` | 0.3k | `src/net/wintest` + `tests/` | The simulator becomes a test harness. |

### 4.2 Do not port; replace with a library

AeroWizard, AquaGauge, CubicSpline, CustomScrollBar, DotNetZip, GreatMaps,
HamLibSharp, NDDE, OrbitTools, OxyPlot, SerializableGenerics, SQLiteDatabase
(a thin ADO.NET wrapper), BouncyCastle.

### 4.3 Key algorithms (port exactly; golden-test them)

**Geometry:** `ScoutBase.Core/Propagation.cs`. Distances are in km, heights in
m, angles in rad, and `radius` is the effective earth radius in km
(`6371 × k_factor`). Upstream's per-band defaults (since V1.3.0.4) are k = 1.6, 1.6, 1.5
and 1.4 for 50, 70, 144 and 432 MHz, and 1.33 above (`core/band_settings.h`).

- `EpsilonFromHeights(h, dist, H, R)`: the elevation angle from an observer at
  height h to an object at height H, dist km away.
- `HeightFromEpsilon(h, dist, eps, R)`: the minimum height that is visible
  above angle eps.
- `ThetaFromHeights`, `DistanceFromEpsilon`, `SlantRangeFromHeights`,
  `VisibilityDistance`.
- `F1Radius(qrg_GHz, d1_km, d2_km) = sqrt(300/qrg · d1·d2/(d1+d2))` in m (the frequency is in **GHz**; every upstream caller passes `Bands.ToGHz`), the first
  Fresnel zone.
- `DopplerShift(qrg, v) = qrg − qrg·c/(c+v)`.

**Station horizon:** `PropagationHorizon.EpsilonMaxFromPath` and
`GetHorizon`. For each bearing, take the maximum elevation angle over the
terrain plus the F1 clearance, then add local obstructions.

**Propagation path:** `PropagationPath.cs` plus
`PropagationDatabase.cs:~540`. Sample the great circle at the model's step
width. At each point compute `min_H = max(HeightFromEpsilon(h1, d1, eps1_min),
HeightFromEpsilon(h2, d2, eps2_min))`. This is the lowest aircraft altitude
that both stations can see.

**Nearest planes and potential:** `AircraftDatabase.GetNearestPlanes`
(`AirScout.Aircrafts/AircraftDatabase.cs:~2530`). Find up to four
intersections between the plane and the path: along its track, at
bearing12 ± 90°, and against its track. Pick the minimum QRB, then score:

- **100**: near the path (QRB ≤ maxdist) and `alt > min_H`.
- **50**: near the path, but `min_H ≤ maxalt` and `AltDiff > −maxdelta`
  (upstream writes `> maxdelta`, which cannot hold there; deviation D29).
- **75**: far from the path but heading into it, and it will be high enough.
- **50**: far and heading in, but too low by no more than maxdelta.
- **0**: otherwise.

Also compute Eps1/Eps2, Theta1/Theta2, Squint, Angle, and the minutes to
crossing. **Known upstream issue:** in the "far" branch, Squint uses `imin`
instead of `i1` (deviation D5). Correct it, document the change, and keep a
test.

**Elevation tiles (upstream; for reference only — JetSked uses its own `.jskt`
format, see `docs/elevation-format.md`):** `ElevationTileDesignator` is keyed by a **6-character
Maidenhead locator** (`TileIndex`). It stores Rows×Columns of `short`
elevations as a BLOB, plus min and max values. Tiles are distributed as one
zip per 4-character square:
`{UpdateURL}/{loc[0:2]}/{loc[0:4]}.zip` containing `*.loc` files. Models are
GLOBE (~1 km), SRTM3 (90 m), SRTM1 (30 m), ASTER3 and ASTER1. Each model
has its own default step width.

**Maidenhead:** support 4, 6, 8 and 10 character locators, and
`PositionInRectangle` (centre and the corners). Validate them with
`MaidenheadLocator.Check`.

### 4.4 Plane feeds

Upstream contract: `AirScout.PlaneFeeds.Plugin/IPlaneFeedPlugin.cs`. The C++
equivalent is:

```cpp
class IPlaneFeed {
public:
  virtual ~IPlaneFeed() = default;
  virtual QString name() const = 0;  virtual QString version() const = 0;
  virtual QString info() const = 0;  virtual QString disclaimer() const = 0;
  virtual bool hasSettings() const = 0;
  virtual QJsonObject settings() const = 0; virtual void setSettings(const QJsonObject&) = 0;
  virtual void start(const FeedArgs&) = 0;
  virtual std::vector<PlaneReport> poll(const FeedArgs&) = 0;  // runs off the GUI thread
  virtual void stop() = 0;
};
```

`PlaneReport` fields come from `PlaneFeedPluginPlaneInfo`: Time, Hex, Call,
Reg, Lat, Lon, Alt (ft), Track, Speed (kt), Type, Manufacturer, Model,
Country, Category, From, To, VSpeed, Ground. Mark a missing value with
`std::optional` or NaN, never `double.MinValue`.

**Validate reports.** Reject NaN, out-of-range coordinates and ground
traffic. Upstream corrected this in 1.4.2.0.

Feeds, in priority order: Dump1090/Readsb/tar1090 `aircraft.json` (local),
BinCraft and PublicBinCraft (zstd), ADSBOne, ADSBSupport, OpenSky (OAuth2
client-credentials), VRSWebServer, FlexJSON, AirScoutServer, and RTL1090.
FlexJSON is user-configurable JSON paths with `%MINLAT%`, `%MAXLAT%`,
`%MINLON%`, `%MAXLON%`, `%MYLAT%` and `%MYLON%` placeholders. RTL1090 is raw
Mode-S over TCP, decoded by `src/adsb`.

### 4.5 Network protocols (must stay wire-compatible)

**Win-Test style UDP.** The reference is `WinTest/WinTest.cs`, which is newer
than `AirScout/WinTest.cs`.

- Frame: `<MSG>: "<src>" "<dst>" "<data>"<extra><cksum>`, ASCII.
- Checksum: the byte sum of everything before it, OR `0x80`.
- Message IDs: STATUS, PKTRCVD, SETAZIMUTH, SETELEVATION, SETAZEL,
  ASADDWATCH, ASREMOVEWATCH, ASWATCHLIST, ASSETPATH, ASSHOWPATH, ASNEAREST.
  These are sent as the **enum name text**, not the number.
- Server port: `Server_Port`. It listens on UDP and broadcasts replies.
- `ASSETPATH`/`ASSHOWPATH` data is `<qrg>,<mycall>,<myloc>,<dxcall>,<dxloc>`.
- `ASNEAREST` reply data is `<utc "u">,<mycall>,<myloc>,<dxcall>,<dxloc>,<count>,`,
  followed by `<call>,<cat>,<intqrb>,<potential>,<mins>` for each plane.
- Tracking broadcasts:
  - Win-Test style: SETAZIMUTH with data `AUTO`, extra ` 00 AAA`.
  - AirScout style: the same, plus SETELEVATION, plus SETAZEL with
    `" 00 <az F8> <el F8>"` in invariant culture.

  Ports are `Track_UDP_WinTest_Port` and `Track_UDP_AirScout_Port`.

**Serial rotators:** GS-232A AZ and AZ/EL (see `MapDlg.cs:~7915`). Also offer
hamlib `rotctld`.

**Built-in web server** (`AirScout/Webserver.cs:~1150`). It serves
`wwwroot/` plus these JSON endpoints:

- `/planes.json`, `/AircraftList.json`
- `/version.json`, `/settings.json`
- `/bands.json`, `/bandvalues.json`
- `/aircraftcategories.json`
- `/location.json`, `/qrv.json`
- `/elevationpath.json`, `/propagationpath.json`
- `/nearestplanes.json`, `/airports.json`
- `/planefeedsettings.json`

Keep the paths, the query parameters and the JSON shapes unchanged, with one
exception: `/settings.json` and `/planefeedsettings.json` keep their shape but
**blank every secret field** (passwords, API keys, client secrets). External
tools (AirScoutViewClient, loggers) depend on them. Bind to a configurable
address; the default is `127.0.0.1`, not `+`.

### 4.6 Databases

Keep the upstream SQLite schemas. The `CREATE TABLE` statements are in
`AircraftDatabase.cs`, `AircraftPositionDatabase.cs`, `StationDatabase.cs`,
`ElevationDatabase.cs`, `PropagationDatabase.cs`, `MapDatabase.cs` and
`SignalDatabase.cs`. **Existing AirScout `.db3` files are not imported.**
Elevation uses JetSked's `.jskt` tiles, not the upstream elevation database,
and upstream propagation caches were computed on different terrain data, so
JetSked builds its own caches. Like upstream, keep one propagation cache per
elevation model (`propagation/{globe,glo90,glo30}.db3`).

Schema rules:

- Add a `PRAGMA user_version` to each database and run migrations forward
  only.
- `LastUpdated` columns hold Unix seconds (INT32). Watch out for 2038 and
  store them as INTEGER, which is 64-bit in SQLite.

**No airscout.eu updaters.** Do not port upstream's `ElevationData`,
`StationData`, `RigData`, `MapData` or `AircraftData` updaters. The
application and its bundled reference data (aircraft, airports) are updated
through the distribution: RPM, `.deb` and Flatpak. The only runtime downloads
are the ones listed in `docs/privacy.md` (elevation tiles from the JetSked
mirror, map tiles, plane feeds, the opt-in tar1090-db). Upstream's
location/QRV upload (`/usr/upload_location.php`, `/usr/upload_qrv.php`) stays
unbuilt; see `docs/privacy.md`.

---

## 5. Coding rules

- C++23 with RAII. Do not use raw `new`/`delete` outside the Qt parent/child
  tree.
- Use `std::span` and `std::optional`, and `std::expected` for fallible I/O.
- Use only C++23 features that both GCC 14 and Clang 19 with libstdc++ 14
  support; CI enforces this with the Debian 13 compilers. Do not rely on
  `std::print`, `import std` or other features that are missing or partial
  there.
- Format with `clang-format` and check with `clang-tidy`. The configs are in
  the repo root. Build with `-Wall -Wextra -Wpedantic -Werror` in CI.
- Units belong in names or types: `alt_m`, `dist_km`, `qrg_mhz`, `eps_rad`.
  Upstream mixes feet/metres, knots/km/h and degrees/radians freely. **Convert
  at the feed boundary**: internal values are always SI-ish (m, km, rad, m/s),
  and the UI converts for display.
- Threading:
  - The GUI thread never does network, DB or elevation work.
  - Use a worker `QThread`, or `QtConcurrent`, for each subsystem: feeds,
    elevation updater, station updater, propagation calc and tracking.
  - Communicate through signals and slots, or lock-free queues.
  - Upstream had to resolve a deadlock here (1.4.4.2), so design
    cancellation in from the start with `std::stop_token`.
- No global mutable singletons like upstream's `Properties.Settings.Default`.
  Pass a `Settings` object explicitly. Keep a typed settings struct with
  `load`/`save`.
- Logging uses `qCDebug`/`qCInfo`/`qCWarning(jetsked_<module>)`. Never log
  API keys or OpenSky secrets.
- Secrets (OpenSky client secret, Thunderforest key) go in the libsecret
  keyring via QtKeychain, never in plain config.
- UI strings use `tr()`. Upstream is English with German comments; translate
  comments to English when porting.

---

## 6. Testing and verification

- `ctest --test-dir build` must pass before you hand work back to the human
  for review.
- **Golden tests:** for maths, locator, propagation path, horizon and
  nearest-plane scoring, capture reference values from upstream AirScout
  (run under Mono **by the human, on demand, outside this repo**). When a
  task needs upstream output, stop and ask the human to run AirScout and
  capture it; never install or run Mono yourself. Store
  them in `tests/data/golden/*.json` and check them to ±1e-6 relative, or ±1 m for
  heights.
- **Where JetSked corrects upstream behaviour in a way that changes a
  number**, the golden test still checks the upstream value through a
  test-only switch that reproduces the upstream behaviour. A separate test
  checks JetSked's corrected value, with a
  comment pointing at the `docs/upstream-deviations.md` entry.
- Test the UDP protocol with byte-exact frames, including the checksum.
  `WinTestSimulator` behaviour becomes a test fixture.
- Test each feed parser against a recorded response in `tests/data/feeds/`.
  Unit tests never hit the network.
- Run tests under `-fsanitize=address,undefined` in CI.
- Build: `cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build`.

---

## 7. Milestones

1. **Core:** `src/core` with golden tests (LatLon, Maidenhead, Propagation
   maths).
2. **Elevation:** download `.jskt` tiles from the JetSked mirror (verifying
   each manifest `sha256`), decode them, then ElevationPath and horizon.
3. **Propagation:** path and horizon, plus `jetsked-cli path --my JO50 --dx JN59 --band 144`.
4. **Aircraft:** aircraft DB, one local feed (dump1090/readsb), and
   `GetNearestPlanes`.
5. **Net:** Win-Test UDP server and web server, wire-compatible.
6. **App:** main window with map, path, planes, elevation chart, options and
   first-run wizard.
7. **Tracking:** hamlib CAT (Doppler) and rotator output.
8. **Rest:** remaining feeds, history/replay, watchlist/multi-mode, crossing
   history, signals, packaging.
9. *(Later)* RainScout.

---

## 8. Agent etiquette

- `TODO.md` holds the actionable work list. **Remove an item the moment it is
  completed.** Delete the line, don't tick it. If an item is only partly done,
  rewrite it to describe what is left.

- Read the policy docs before touching their area:
  - `docs/data-sources.md`: elevation, aircraft and airport data, and the
    upstream server;
  - `docs/plane-feeds.md`, `docs/map-providers.md`, `docs/privacy.md`;
  - `docs/toolchain.md`;
  - `UX.md`: binding rules for every window, dialog and menu;
  - `THIRD_PARTY.md`.

  A doc marked "pending maintainer approval" is a proposal, not a rule.
- Before porting a class, read the upstream file **and** its call sites in
  `MapDlg.cs`/`OptionsDlg.cs`. Much of the business logic sits inside the UI
  code.
- When you port a function, cite its origin in a comment, for example
  `// port of ScoutBase.Core/Propagation.cs:EpsilonFromHeights`. Note any
  behavioural change and why.
- Check `AirScout/VersionHistory.txt` for issues upstream already
  corrected. Do not re-introduce them.
- Never create generated data (tiles, `.db3`, zips) or secrets in a path that
  `.gitignore` does not cover.
- Never run state-changing git or `gh` commands (see "Git is human-only" at
  the top).
- If an upstream behaviour is ambiguous or looks incorrect, correct it, add a test, and
  record it in `docs/upstream-deviations.md`.
