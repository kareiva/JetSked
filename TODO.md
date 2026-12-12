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
- [ ] Obtain sample upstream SQLite databases: stations, aircraft and
      propagation. Elevation is not needed; JetSked uses its own `.jskt`
      tiles. Record where each came from and its licence. The stations sample must follow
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

Goal: an empty but complete build that compiles, tests, lints and packages,
with no features yet.

### Build system

- [ ] Root `CMakeLists.txt` with C++23 (`CMAKE_CXX_STANDARD 23`, extensions
      off), warning flags (`-Wall -Wextra
      -Wpedantic`, plus `-Werror` in CI), and the `JETSKED_BUILD_GUI`,
      `JETSKED_BUILD_TESTS` and `JETSKED_BUILD_TOOLS` options.
- [ ] `CMakePresets.json` with `debug`, `release`, `relwithdebinfo` and `asan`
      (address + undefined sanitizers) presets, using the Ninja generator.
- [ ] Dependency discovery:
  - Qt6 components: Core, Network, Sql, Widgets, SerialPort, HttpServer and
    Charts;
  - hamlib, libzip and zstd via `pkg-config`;
  - SQLite3;
  - Catch2 v3 (`catch-devel` on Fedora; `catch2-devel` is v2).

  Print a clear error naming the distro package for anything missing.
- [ ] `cmake/` helpers: a `jetsked_add_library()` function that applies the
      common flags, include directories and the logging category.
- [ ] Generate a version header from `git describe` and the project version
      (SemVer, starting at `0.1.0`).

### Source tree skeleton

- [ ] Create the library targets with a placeholder source file and a public
      header directory each:
  - `src/core`, `src/elevation`, `src/stations`, `src/aircraft`, `src/adsb`;
  - `src/planefeeds`, `src/propagation`, `src/cat`, `src/net`, `src/maps`,
    `src/signals`.
- [ ] Set up the dependency graph between targets so that `core` depends on
      nothing GUI-related. Enforce this with CMake: no Qt Widgets in any
      non-`app` target.
- [ ] Add a `src/cli` executable, `jetsked-cli`, with `--version`, `--help`
      and an empty subcommand dispatcher (`path`, `horizon`, `server`).
- [ ] Add a `src/app` executable, `jetsked`, that opens an empty
      `QMainWindow` with an About dialog showing the version, the GPL-3.0-only
      notice and the AirScout credit.
- [ ] Add a `tools/` placeholder `CMakeLists.txt` that is off by default.

### Cross-cutting infrastructure

- [ ] Logging: one `QLoggingCategory` per module (`jetsked.core`,
      `jetsked.elevation` and so on), plus an optional log file in
      `$XDG_STATE_HOME/jetsked/log/`.
- [ ] Paths: a helper that resolves the XDG config, data, cache and state
      directories, with a `--portable`/env override for tests.
- [ ] Settings: a typed `Settings` struct with `load`/`save` through
      `QSettings`. Start it empty; it grows with features. No global
      singleton.
- [ ] Units: strong types or helpers for `Meters`, `Kilometers`, `Feet`,
      `Knots` and `Radians`/`Degrees`, with conversion functions, and unit
      tests for them.
- [ ] Error handling: a `jetsked::Result<T>` alias over `std::expected` with
      a project error type, in `core`.
- [ ] Cancellation: a worker base class for `QThread` with `std::stop_token`
      support.
- [ ] Database: a SQLite connection wrapper with one connection per thread,
      WAL mode, `PRAGMA user_version` and a forward-only migration runner.

### Tests

- [ ] `tests/CMakeLists.txt` with Catch2 v3 wired into `ctest`
      (`catch_discover_tests`).
- [ ] A sample unit test per library target, so every target is built and
      linked under test.
- [ ] A golden-test loader that reads `tests/data/golden/*.json` and compares
      with relative and absolute tolerances.
- [ ] A fixture helper that creates a throw-away XDG directory tree per test.

### Code quality

- [ ] `.clang-format` (based on LLVM or Qt style; pick one) and `.clang-tidy`
      (bugprone, modernize, performance and readability checks, tuned).
- [ ] `.editorconfig`.
- [ ] A script, `scripts/check-spdx.sh`, that fails if any file under
      `src/`, `tests/` or `tools/` lacks `SPDX-License-Identifier:
      GPL-3.0-only` or the line `Copyright (C) 2026 The JetSked contributors`.
- [ ] A `.gitignore` covering `build/`, `*.db3`, downloaded zips, tile caches,
      IDE files and `CMakeUserPresets.json`.

### CI (GitHub Actions)

- [ ] `.github/workflows/ci.yml`: build and test on `push` and
      `pull_request`. Use a matrix of Fedora 44 and Debian 13
      containers × GCC and Clang. The `ubuntu-latest` runner only hosts the
      containers; Ubuntu itself is not a target. Check out **without** submodules; the
      upstream reference is never built.
- [ ] Add an `asan` job to `ci.yml` that runs the `asan` preset.
- [ ] `.github/workflows/lint.yml`: clang-format (diff check), clang-tidy and
      `scripts/check-spdx.sh`.
- [ ] Pin every third-party action to a full commit SHA, with the version tag
      in a comment, and set `permissions: contents: read` by default.
- [ ] Cache ccache and dependency downloads between workflow runs.
- [ ] `.github/` housekeeping: issue templates (bug, feature), a PR template
      with a checklist (tests, SPDX and copyright header, DCO sign-off,
      `TODO.md` updated), and
      `CODEOWNERS`.

### Documentation and packaging stubs

- [ ] `README.md`: what JetSked is, its relation to AirScout, its licence,
      build instructions and dependency package names per distribution.
- [ ] `docs/upstream-deviations.md`: start with the `GetNearestPlanes`
      "far" branch Squint null bug (§4.3 of `AGENTS.md`).
- [ ] Packaging stubs under `packaging/`:
  - a `.desktop` file;
  - AppStream metainfo with ID `io.github.kareiva.JetSked` and the
    GPL-3.0-only `project_license`;
  - a placeholder icon: new artwork or a freely licensed icon, never an
    upstream one;
  - a Flatpak manifest skeleton, an RPM spec skeleton, and CPack `.deb`
    settings.
- [ ] A CMake `install()` rules skeleton covering the binaries, the
      `.desktop` file, the metainfo file, icons, and `share/jetsked/`.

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
