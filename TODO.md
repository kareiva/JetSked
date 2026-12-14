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

These items block later milestones in `AGENTS.md` §7. Each one names the
milestone it blocks.

### Data

- [ ] **(human)** Build and upload the remaining elevation models with
      `tools/elevation/build_tiles.py`: glo30 (estimated 15–20 h,
      bandwidth-bound, ~100–150 GB) and globe (NOAA is slow, ~5 h, < 1 GB).
      Upload the tiles first and the model's `manifest.json`, then the
      regenerated `index.json` and `NOTICE.txt`, last. glo90 is complete and
      live at `https://qrz.lt/ly2en/elevation/v1/` (2026-12-13).

  **Blocks:** the glo30 and globe models only; glo90 works now.

- [ ] Hand-make test fixtures in `tests/data/feeds/` for the remaining feed
      formats:
  - readsb, dump1090 and tar1090 `aircraft.json`;
  - VRS `AircraftList.json`;
  - Beast binary and AVR raw frames;
  - the upstream AirScoutServer `planes.json`.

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

## Stage 2 — Core (Milestone 1)

Ported on 2026-12-12 with hand-derived tests (`src/core`: geo, maidenhead,
propagation_math, band, band_settings, callsign, plane; `jetsked-cli loc` and
`qrb`). Deviations D11–D14 are recorded. What is left:

- [ ] **(human)** Capture golden sets G1–G3 (inputs in
      `docs/golden-requests.md`); then add `tests/data/golden/core_*.json` and
      golden tests for `geo`, `maidenhead` and `propagation_math`. Where a
      deviation (D12, D13) changes an upstream result, check the upstream value
      through a test-only switch, as `AGENTS.md` §6 requires.

## Stage 4 — Propagation (Milestone 3)

Done on 2026-12-13: eps-min loop over a terrain profile, `PropagationPath`
(info points, intersection, mid point), `PropagationCache`
(`propagation/<model>.db3`), the path builder on `ElevationPath` with the
cache in front, `PropagationHorizon` (360 bearings, local obstructions, cached
as a JetSked BLOB), and `jetsked-cli path` / `horizon` (text, CSV, JSON).
Deviations D20–D24. Checked against the live mirror: `path --my JO50 --dx
JN59 --band 144` and `horizon --loc KO24pq --band 432 --dist 50`. What is left:

- [ ] **(human)** Capture goldens G4/G5 (`docs/golden-requests.md`); then add
      `tests/data/golden/path_*.json` and `horizon_*.json` tests that feed
      upstream's exported terrain profile into `epsilonMinFromProfile` and the
      horizon loop, with `Quirks::Upstream` where D20–D24 change a number.

## Stage 6 — Aircraft and local feed (Milestone 4)

Goal: aircraft reference data, a live plane cache, the readsb/dump1090/tar1090
feed and `GetNearestPlanes`.
Exit: `jetsked-cli nearest --my JO50 --dx JN59 --band 144 --feed
readsb=http://localhost:8080/data/aircraft.json` lists planes with potential
and minutes to crossing; fixture and golden tests pass.

- [ ] Aircraft reference data still missing: extract FAA JO 7360.1 into
      `types.csv` (PDF only; see `tools/aircraftdata/README.md`), transcribe
      the registration prefixes (`AircraftRegistrations`), run the builder
      and install `aircraft.db3`, `airlines.db3` and `NOTICE.txt` with the
      packages.
- [ ] **(human)** Capture golden G6 (`docs/golden-requests.md`); then add the
      `nearest` golden test (with `Quirks::Upstream` for D5, D28, D29).
- [ ] Live check of `jetsked-cli nearest` with an airborne plane in view: the
      parser read the maintainer's receiver (old dump1090 format) on
      2026-12-13, but only ground traffic had positions then.

## Stage 7 — Net (Milestone 5)

Goal: a wire-compatible Win-Test UDP server and the built-in web server.
Exit: a simulator test passes byte-exact ASSETPATH → ASNEAREST, and the JSON
endpoints match the recorded shapes. The frame codec can start right after
Stage 2.

- [ ] **(human)** Capture the upstream web server samples listed in
      `docs/golden-requests.md` G7 into `tests/data/web/upstream/`; then
      compare `tests/unit/test_web_server.cpp`'s shapes against them (the
      tests currently check shapes written from `Webserver.cs`).
- [ ] Web UI (`share/jetsked/wwwroot`): it reads the plane feed's URL from
      `/planefeedsettings.json` and polls it from the browser as VRS JSONP;
      point it at the server's own `/AircraftList.json` instead (needs JSONP
      `callback=` support there).
- [ ] **(human)** Try `jetsked-cli server --feed readsb=URL` with a real
      Win-Test or wtKST on the LAN (ASSETPATH → ASNEAREST, watch list). The
      byte format is tested against hand-computed frames, not yet against a
      real client.

## Stage 9 — App (Milestone 6)

- [ ] **(human)** Try OpenSky with your own API client: Planes ▸ OpenSky.
- [ ] ON4KST chat follow-ups: show the users' away state (the meaning of the
      `state` field is not known yet), make a private message easier than
      typing `/cq CALL text`, and add an option to reconnect at start-up if
      the chat was connected when JetSked closed.

Goal: a usable Widgets UI on top of the core classes. Rewrite; do not
transliterate. Exit: the first-run wizard, elevation download, path display,
live planes, elevation chart and options all work.

- [ ] `MainWindow` follow-ups: open the horizon and station dialogs from it,
      Multi mode with the watch list, and remember the window layout.
- [ ] Options dialog: pages for the station and map provider (`Settings`
      has them; the main window edits them in its tool bar and menus).
- [ ] Settings importer (`appcore/settings_import.h`, tested on hand-made
      fixtures): check it against the real samples from Stage 0, add the
      proposed `Settings` fields it fills, and run it once on first start.

## Stage 10 — Tracking (Milestone 7)

Goal: hamlib Doppler correction and rotator output.
Exit: tracking a plane drives `rotctld` and the UDP broadcasts; the hamlib
dummy rig receives the corrected frequency in tests.

- [ ] `cat/rig`: hamlib/`rigctld` wrapper in a worker; tests use the dummy model.
      The rigctld address and port are already in Settings (`[rig]`) and on
      the Options ▸ Hamlib tab; nothing connects to them yet.
- [ ] `DopplerTracker`, from `AirScout.CAT` and `MapDlg.cs` (~8060–8180),
      including RIT/split reset on exit.
- [ ] `cat/rotator`: GS-232A AZ and AZ/EL over QtSerialPort, driven by the
      existing `cat::RotatorPolicy` (rotctld output is done:
      `cat::RotctldClient`, `gui::RotatorController`). Test over a pty loopback.
- [ ] UDP tracking broadcasts (Win-Test and AirScout styles), byte-exact tests.
- [ ] Tracking file outputs (native and WSJT).

## Stage 11 — Rest (Milestone 8)

Independent items:

- [ ] `src/adsb`: port LibADSB (Mode-S replies, identification, CPR position,
      velocity), tested with the Beast/AVR fixtures.
- [ ] One item per remaining feed, each with a fixture test: Beast/AVR TCP,
      VRS, FlexJSON, AirScoutServer, self-hosted
      binCraft (zstd).
- [ ] History replay, crossing history and JSON/CSV analysis export.
- [ ] `src/signals` (`SignalDatabase.cs`) and its chart.
- [ ] Multi-path/watchlist mode.
- [ ] `tools/`: HorizonGenerator and CATCheck ports.
- [ ] Finish the Flatpak, RPM and `.deb` packaging, AppStream screenshots, and
      a per-feature network disclosure in the README. These packages are also
      how bundled reference data (aircraft, airports) gets updated (D8).
- [ ] Flatpak: add hamlib, libzip and qtkeychain modules with pinned sha256
      sources to `packaging/flatpak/io.github.kareiva.JetSked.yml`, and build it.
- [ ] Run `.github/workflows/release.yml` once by hand (`workflow_dispatch`
      dry run; the `.deb` was never built locally), then install both
      artifacts in clean Fedora 44 and Debian 13 systems and start `jetsked`
      and `jetsked-cli` to catch missing runtime dependencies. Also start the
      standalone tarball and AppImage on a desktop session (X11 and Wayland)
      of a distribution other than Debian; CI only starts them offscreen.
- [ ] **(human)** Create the release signing key and add the repository
      secrets `JETSKED_GPG_PRIVATE_KEY` and `JETSKED_GPG_PASSPHRASE`; tag
      builds fail without them.
- [ ] **(human)** Choose where the other packages are published: a Debian
      repository and/or Flathub. (Fedora uses COPR, see `COPR.md`.)
- [ ] `release.yml`: build the Fedora RPM through `packaging/rpm/make-srpm.sh`
      (with `JETSKED_TAG`) and `rpmbuild --rebuild`, so the `.src.rpm` attached
      to GitHub releases carries its version and can be rebuilt (today it
      rebuilds as `0.0.0`). Add `zlib-ng-compat-devel` to its `dnf install`
      line and to `CONTRIBUTING.md`.
- [ ] `jetsked.spec`: let `Source0` point at the pre-release tag
      (`v%{version}%{?prerelease:-%{prerelease}}`), and replace the
      `%(date)` changelog entry with a fixed one written by `make-srpm.sh`
      (the tag's date), so rebuilds are reproducible.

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
