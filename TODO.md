# TODO — JetSked

## Rules

- **Remove a todo item as soon as it is completed.** Delete the line; don't
  tick it, strike it through or move it to a "done" section. Git history is the
  record of finished work.
- If you finish part of an item, rewrite the item so it describes only what is
  left.
- When a stage has no items left, delete the stage heading too.
- Add new items under the stage they block. Keep each item small enough to
  finish in one change.
- Milestones and design rules live in `AGENTS.md`. This file holds only
  actionable work.
- Items tagged **(human)** involve git, GitHub, accounts or contacting
  people. Agents never do these; see "Git is human-only" in `AGENTS.md`.
  Agents may remove such an item once `git log` or `git status` shows it is
  done.

---

## Prerequisites for later milestones

These items block later milestones in `AGENTS.md` §7, not Stage 1. Each one
names the milestone it blocks.

### Data

- [ ] **(human, in progress since 2026-12-12)** Elevation tiles with
      `tools/elevation/build_tiles.py` on a workstation. The glo90 run is
      going at ~3.7 tiles/s, about 2 h for 26,475 tiles. Still to do:
  - finish glo90, run `--verify`, and note the output size;
  - run glo30 (estimated 15–20 h, bandwidth-bound) and globe (NOAA is slow,
    ~5 h);
  - upload `elevation/v1/` to `https://qrz.lt/ly2en/jetsked/`, tiles first
    and the manifests and `index.json` last;
  - check that `https://qrz.lt/ly2en/jetsked/elevation/v1/index.json` loads.

  **Blocks:** Milestone 2 (elevation).

- [ ] Hand-make test fixtures in `tests/data/feeds/` for the remaining feed
      formats:
  - readsb, dump1090 and tar1090 `aircraft.json`;
  - VRS `AircraftList.json`;
  - Beast binary and AVR raw frames;
  - the upstream AirScoutServer `planes.json`;
  - an OpenSky `states/all` mock.

  Build each from the format docs listed in `docs/plane-feeds.md`. Never use
  recorded OpenSky, ADSBOne or airplanes.live data. An adsb.lol fixture is
  already recorded. **Blocks:** Milestone 4 (feed parsers).

### Upstream reference data (human runs AirScout under Mono, on demand)

Ask the human when one of these is needed; give the exact inputs to run and
the output format wanted. Agents never install or run Mono.

- [ ] Run upstream AirScout and capture golden values into
      `tests/data/golden/`. **Blocks:** Milestones 1–4 (the maths first).
  - [ ] `Propagation.*` maths (EpsilonFromHeights, HeightFromEpsilon,
        ThetaFromHeights, DistanceFromEpsilon, F1Radius, VisibilityDistance)
        over a grid of inputs.
  - [ ] Maidenhead ↔ lat/lon for 4, 6, 8 and 10 character locators, all
        `PositionInRectangle` variants.
  - [ ] Great-circle distance, bearing and intersection points (LatLon).
  - [ ] Elevation path and horizon for 3–5 fixed station pairs. Also export
        upstream's sampled elevation profile for each pair, so that tests feed
        identical terrain into our algorithm. Our DEMs differ from upstream's.
  - [ ] Propagation path `min_H` profile for the same pairs and bands.
  - [ ] `GetNearestPlanes` output for a recorded plane snapshot.
- [ ] Obtain sample upstream SQLite databases: stations and aircraft, to check
      the schemas. Elevation and propagation are not needed; neither is
      imported. Record where each came from and its licence. The stations sample must follow
      the outcome of the station-database privacy review: use fake callsigns
      or anonymise it. **Blocks:** Milestones 3–4 (database compatibility).
- [ ] Record byte-exact Win-Test/AirScout UDP frames for every message type,
      both requests and replies, using upstream or `WinTestSimulator`.
      **Blocks:** Milestone 5 (net).
- [ ] Collect sample upstream settings files, Windows `user.config` (XML) and
      Mono JSON, for the one-time settings import. Strip callsigns and keys.
      **Blocks:** the settings importer (Milestone 6).
- [ ] Capture sample responses from every web-server JSON endpoint
      (`/planes.json`, `/nearestplanes.json` and the rest) for API
      compatibility tests. **Blocks:** Milestone 5 (net).

---

## Stage 1 — Scaffolding

Written on 2026-12-12: build system, presets, module skeleton, core
infrastructure, tests, lint configs, CI and packaging stubs. What is left:

- [ ] **(human)** Install the missing build dependencies on the dev machine
      (`qt6-qthttpserver-devel qt6-qtcharts-devel qt6-qtserialport-devel
      qtkeychain-qt6-devel libzip-devel catch-devel clang-tools-extra`).
      Then run `cmake --preset debug && cmake --build --preset debug &&
      ctest --preset debug`, and the `asan` preset, and fix what fails.
      So far only `src/core` has been compile-checked (GCC and Clang, clean).
- [ ] Run `clang-format` and `clang-tidy` over the tree once
      `clang-tools-extra` is installed, and fix or tune what they report.
- [ ] Check that the first GitHub Actions run of `ci.yml` and `lint.yml`
      passes on Fedora 44 and Debian 13 (the Debian package names come from
      `docs/toolchain.md` and are untested).
- [ ] Flatpak: add hamlib, libzip and qtkeychain modules with pinned sha256
      sources to `packaging/flatpak/io.github.kareiva.JetSked.yml`, and build it.

---

## Stage 2 — Core (Milestone 1)

Goal: geodesy, Maidenhead, propagation maths, bands, callsigns and the plane
value types in `src/core`, with golden tests.
Exit: `ctest -R core` passes with goldens; `jetsked-cli loc JO50vs` and
`jetsked-cli qrb JO50 JN59` print position, distance and bearing.
Every item can start now against hand-derived values; golden tests replace
those checks when the human's captures (G1–G3) arrive.

- [ ] `core/latlon.h`: `GeoPoint`/`GeoRect`, port of `ScoutBase.Core/LatLon.cs`
      (`Distance`, `Bearing`, `MidPoint`, `DestinationPoint`, R = 6371 km).
      Test: `tests/unit/test_latlon.cpp`.
- [ ] `IntersectionPoint` returning `std::optional<GeoPoint>`
      (`LatLon.cs:IntersectionPoint`), keeping the NaN guard and null cases.
      Test identical points, parallel tracks and the antimeridian.
- [ ] `core/maidenhead.h`: port of `MaidenheadLocator.cs` and
      `GeographicalPoint.cs`: `Check`, `LocFromLatLon` (precision 4/6/8/10,
      lowercase, autolength), `LatLonFromLoc` for all nine
      `PositionInRectangle` values, `BoundsFromLoc`, `GetSubGrids`. Test:
      `test_maidenhead.cpp` with a round-trip property test.
- [ ] `core/propagation_math.h`: port of all nine `ScoutBase.Core/Propagation.cs`
      functions with unit-suffixed parameters (`F1Radius` takes GHz). Test:
      `test_propagation_math.cpp`.
- [ ] `core/band.h` (`Band.cs`: enum, `ToHz/ToMHz/ToGHz`, parse/format) and
      `core/band_settings.h` (per-band K-factor, F1 clearance, max distance,
      squint and elevation defaults from `AirScout.Core/BandSettings.cs` and
      `Settings.settings`).
- [ ] `core/callsign.h`: `Check`, `Cut`, `Prefix` (`Callsign.cs`), merging the
      non-duplicate parts of `WCCheck.cs`.
- [ ] `core/plane_info.h` and `plane_category.h`: SI-unit `PlaneInfo` with
      optional fields, and category strings (`AirScout.Core/PlaneInfo.cs`,
      `PlaneCategory.cs`).
- [ ] **(human)** Capture golden sets G1–G3 (inputs in
      `docs/golden-requests.md`); then add `tests/data/golden/core_*.json` and their tests.
- [ ] `jetsked-cli loc` and `qrb` subcommands, C-locale output.

## Stage 3 — Elevation (Milestone 2)

Goal: read `.jskt` tiles, download them from the mirror with `sha256`
checks, and build elevation paths.
Exit: `jetsked-cli elevation fetch --bbox 54,25,55,26 --model glo90` works
against the live mirror; `jetsked-cli elevation at 54.68 25.28` and
`elevation path --my KO24pq --dx JO62qm` work.
Everything except the last item works on synthetic tiles made by the tests.

- [ ] `elevation/jskt_reader`: header, version check, zstd, row-delta undo,
      CRC-32 (`docs/elevation-format.md`). Test with a test-side encoder and
      corrupt, truncated and wrong-version tiles.
- [ ] `elevation/tile_grid.h`: sample position from `lat0/lon0/dlat/dlon`;
      bilinear interpolation across tile edges; GLOBE pixel-is-area versus
      Copernicus pixel-is-point; widening Copernicus longitude spacing.
- [ ] `ElevationModel` enum (`globe`/`glo90`/`glo30`, mapped to upstream
      GLOBE/SRTM3/SRTM1) with step widths 1000/90/30 m
      (`ElevationDatabase.cs:GetDefaultStepWidth`).
- [ ] `TileStore`: thread-safe LRU of decoded tiles under
      `$XDG_DATA_HOME/jetsked/elevation/<model>/`. A tile missing from the
      manifest is 0 m; glo30 falls back to glo90, then 0.
- [ ] Manifest and `index.json` parser, with a diff of changed tiles.
- [ ] `ElevationDownloader` (QtNetwork in a `Worker`): bbox → tiles, sha256
      check, atomic rename, `JetSked/<version>` User-Agent. Test against a
      local mock server.
- [ ] `ElevationPath`: port `ElevationDatabase.cs:ElevationPathCreateFromLatLon`
      and `ElevationPath.cs` (sample count, `Bearing12` sampling, valid flags).
- [ ] `LocalObstruction` (`LocalObstruction.cs`), guarded against distance 0,
      NaN and bearing 360.
- [ ] Ship the GLOBE/Copernicus notice text under `share/jetsked/`.
- [ ] **(human)** Once the mirror is up, fetch one square with
      `jetsked-cli elevation fetch` and confirm it matches `--verify`.

## Stage 4 — Propagation (Milestone 3)

Goal: propagation path (eps min, min_H profile), the 360° horizon and the
propagation cache.
Exit: `jetsked-cli path --my JO50 --dx JN59 --band 144` prints eps min and a
min_H profile (CSV/JSON); `jetsked-cli horizon --loc KO24pq --band 432` works;
goldens G4/G5 pass.

- [ ] `propagation/propagation_path`: port
      `PropagationDatabase.cs:PropagationPathCreateFromLatLon` (near-field
      suppression, F1 clearance, eps min loop). It takes a terrain profile, so
      goldens can feed upstream's exported profile.
- [ ] `PropagationPath` info points, intersection and mid point
      (`PropagationPath.cs:GetInfoPoint`, `GetIntersectionPoint`, `GetMidPoint`).
- [ ] `propagation/propagation_horizon`: port `PropagationHorizonCreate` and
      `PropagationHorizon.cs:EpsilonMaxFromPath`, with local obstructions;
      cancellable, with per-bearing progress.
- [ ] `PropagationCache`: one DB per elevation model
      (`propagation/<model>.db3`), with the upstream
      `PropagationPath`/`PropagationHorizon` tables and a `user_version`
      migration. No import of upstream caches (D7).
- [ ] `jetsked-cli path` and `horizon` subcommands (JSON and CSV, C locale).
- [ ] **(human)** Capture goldens G4/G5; then add `path_*.json` and
      `horizon_*.json` tests.
- [ ] Record the upstream bugs found in `PropagationPath.cs`,
      `PropagationDatabase.cs` and `PropagationHorizon.cs` (wrong `F1Radius`
      arguments, a horizon loop that never runs, an inverted max-distance
      test) in `docs/upstream-deviations.md`, each with a test.

## Stage 5 — Stations

Goal: a local station and QRV database with the upstream schema, filled only
by the user; no shipped data.
Exit: `jetsked-cli station set XX0AAA --loc JO50vs --height 10` and
`station get` work. Can run in parallel with Stages 3–4.

- [ ] `stations/station_db`: `Location`, `QRV` and LastUpdated tables
      (`StationDatabase.cs`), find-or-create logic from `MapDlg.cs` (~3551–3640)
      and best-case elevation (~3672). Fake callsigns in tests.
- [ ] Default QRV per band (antenna height, gain, power) from upstream defaults.
- [ ] Do not port `StationDatabaseUpdater` (password-protected zips, privacy
      rules); record it in `docs/upstream-deviations.md`.

## Stage 6 — Aircraft and local feed (Milestone 4)

Goal: aircraft reference data, a live plane cache, the readsb/dump1090/tar1090
feed and `GetNearestPlanes`.
Exit: `jetsked-cli nearest --my JO50 --dx JN59 --band 144 --feed
readsb=http://localhost:8080/data/aircraft.json` lists planes with potential
and minutes to crossing; fixture and golden tests pass.

- [ ] `aircraft/aircraft_db`: upstream schema for Aircraft, AircraftType,
      Airline, Airport and registrations (`AircraftDatabase.cs`), with lookups.
- [ ] `tools/aircraftdata/`: build `aircraft.db3` from OurAirports, the FAA
      registry and FAA type designators, and OpenFlights airlines as a
      separate ODbL file (`docs/data-sources.md` §3).
- [ ] Opt-in client-side tar1090-db download, with attribution.
- [ ] `PlaneInfoChecker` (`PlaneInfoChecker.cs`): reject NaN, out-of-range
      values and ground traffic (VersionHistory 1.4.2.0). Relax `Check_Call`:
      any plausible callsign passes, no airline-database requirement (D9).
- [ ] `PlaneInfoCache` (`PlaneInfoCache.cs`), thread-safe.
- [ ] `aircraft/nearest_planes`: port `AircraftDatabase.cs:GetNearestPlanes`
      plus minutes to crossing; fix the Squint null bug (D5) with a test.
- [ ] `planefeeds/iplanefeed.h` (`AGENTS.md` §4.4), `PlaneReport`, `FeedArgs`
      and a `FeedRunner` worker: convert units at the boundary, validate, honour
      429/`Retry-After`, set an explicit library User-Agent, enforce
      disclaimer acceptance.
- [ ] `planefeeds/readsb/`: readsb/dump1090/tar1090 `aircraft.json` feed, tested
      against the fixtures.
- [ ] `aircraft_positions_db`: port `AircraftPositionDatabase.cs` so history is
      recorded from the start.
- [ ] **(human)** Capture golden G6 (a hand-made plane list); then add the
      `nearest` golden test and the `jetsked-cli nearest` subcommand.

## Stage 7 — Net (Milestone 5)

Goal: a wire-compatible Win-Test UDP server and the built-in web server.
Exit: a simulator test passes byte-exact ASSETPATH → ASNEAREST, and the JSON
endpoints match the recorded shapes. The frame codec can start right after
Stage 2.

- [ ] `net/wintest/message`: port `WinTest/WinTest.cs` framing and checksum;
      robust against short or malformed frames. Byte-exact tests.
- [ ] `WinTestServer` (`QUdpSocket` in a worker): move the dispatch logic out of
      `MapDlg.cs` (~7071–7838) into `net/wintest/dispatcher`. Test with a
      `WinTestSimulator`-style harness.
- [ ] `net/web/web_server` (`QHttpServer`): serve `wwwroot`, bind to
      `127.0.0.1` by default, accept query keys in any case.
- [ ] One item per endpoint group, each with a JSON-shape test against the
      recorded samples (version, bands, bandvalues, aircraftcategories,
      location, qrv, elevationpath, propagationpath, nearestplanes, airports,
      planes/AircraftList, planefeedsettings, settings). `settings` and
      `planefeedsettings` blank every secret field (D6).
- [ ] Copy the cleared parts of upstream `wwwroot` into `share/jetsked/wwwroot`
      per the `THIRD_PARTY.md` audit.

## Stage 8 — Maps (part of Milestone 6; can start any time)

Goal: a policy-compliant tile fetcher and cache, and a `QPainter` slippy map.

- [ ] `maps/tile_cache`: GMap.NET `Tiles`/`TilesData` schema (`MapDatabase.cs`)
      plus a side table for ETag/Expires, 7-day minimum. Existing upstream
      tile caches are not imported (D10).
- [ ] `TileFetcher`: viewport plus a small margin only, conditional GET,
      `JetSked/<version>` User-Agent, OSM/OpenTopoMap/Thunderforest (user key
      from the keyring). Test with a mock server.
- [ ] `SlippyMapWidget` (GUI-side target): pan, zoom, always-visible
      attribution, overlay layers (paths, planes, locator grid).

## Stage 9 — App (Milestone 6)

Goal: a usable Widgets UI on top of the core classes. Rewrite; do not
transliterate. Exit: the first-run wizard, elevation download, path display,
live planes, elevation chart and options all work.

- [ ] Extract a `PathController` from `MapDlg.cs` (`UpdatePaths`, `DrawPath`,
      `GetMinH`; ~4109–4600), testable without widgets.
- [ ] Extract a `PlaneController` (~4956–5235), a `TrackCalculator` (az/el,
      slant range, Doppler; ~8060) into `core`, and the watchlist/alarm logic.
- [ ] `MainWindow`: map, overlays, station selectors, status bar; no DB or
      network work on the GUI thread.
- [ ] Elevation/propagation chart with Qt Charts.
- [ ] `OptionsDialog` backed by `Settings`, with secrets in QtKeychain.
- [ ] `FirstRunWizard` (`QWizard`), without upstream's registration step.
- [ ] Horizon, station and feed-disclaimer dialogs.
- [ ] One-time importer for upstream `user.config` XML and Mono JSON settings.
- [ ] Extend the About dialog with the Copernicus, OSM and ODbL credits.

## Stage 10 — Tracking (Milestone 7)

Goal: hamlib Doppler correction and rotator output.
Exit: tracking a plane drives `rotctld` and the UDP broadcasts; the hamlib
dummy rig receives the corrected frequency in tests.

- [ ] `cat/rig`: hamlib/`rigctld` wrapper in a worker; tests use the dummy model.
- [ ] `DopplerTracker`, from `AirScout.CAT` and `MapDlg.cs` (~8060–8180),
      including RIT/split reset on exit.
- [ ] `cat/rotator`: GS-232A AZ and AZ/EL over QtSerialPort, plus `rotctld`.
      Test over a pty loopback.
- [ ] UDP tracking broadcasts (Win-Test and AirScout styles), byte-exact tests.
- [ ] Tracking file outputs (native and WSJT).

## Stage 11 — Rest (Milestone 8)

Independent items:

- [ ] `src/adsb`: port LibADSB (Mode-S replies, identification, CPR position,
      velocity), tested with the Beast/AVR fixtures.
- [ ] One item per remaining feed, each with a fixture test: Beast/AVR TCP,
      VRS, adsb.lol, OpenSky (mocked), FlexJSON, AirScoutServer, self-hosted
      binCraft (zstd).
- [ ] History replay, crossing history and JSON/CSV analysis export.
- [ ] `src/signals` (`SignalDatabase.cs`) and its chart.
- [ ] Multi-path/watchlist mode.
- [ ] `tools/`: HorizonGenerator and CATCheck ports.
- [ ] Finish the Flatpak, RPM and `.deb` packaging, AppStream screenshots, and
      a per-feature network disclosure in the README. These packages are also
      how bundled reference data (aircraft, airports) gets updated (D8).
- [ ] **(human)** Choose where packages are published: a Fedora COPR, a Debian
      repository and/or Flathub.

---

## Backlog (optional)

Optional work that blocks nothing. Pick an item up only when asked.

- [ ] Research public amateur-radio station databases (callsign → locator or
      position) as an optional station-data source. Check each one's licence,
      API terms and redistribution rights against the rules in
      `docs/privacy.md`, and write the findings into `docs/data-sources.md`.
- [ ] Optional ASTER GDEM v3 elevation model (ASTER3/ASTER1 slots), served
      from our own preprocessed mirror. Needs a maintainer Earthdata account
      to fetch the source tiles.
