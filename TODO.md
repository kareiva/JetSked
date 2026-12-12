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

## Stage 0 — Blockers

These must be resolved before, or alongside, Stage 1. Several need a human.

### Repository and legal

- [ ] **(human)** Create the GitHub repository `JetSked` and push the first commit,
      including `.gitmodules` and the `AirScout` submodule pointer (upstream
      `dl2alf/AirScout` at `fbadef0`, V1.4.5.1).
- [ ] **(human)** Configure the GitHub repository:
  - branch protection on `master`: require PRs and passing Actions checks,
    and forbid force-push;
  - enable Dependabot for GitHub Actions versions.
- [ ] **(human)** Decide the copyright line for new source files, for
      example `Copyright (C) 2026 The JetSked contributors`. Also decide
      whether contributions need a DCO sign-off. Stage 1 SPDX headers depend
      on this.
- [ ] **(human)** Decide the application ID (reverse-DNS, for example
      `io.github.<owner>.JetSked`) and the package name (`jetsked`). The
      `.desktop` file, the AppStream metainfo, Flatpak and the D-Bus name all
      need it.
- [ ] Decide the versioning scheme, for example SemVer starting at `0.1.0`,
      with tags `vX.Y.Z`. The Stage 1 version header needs it.
- [ ] Add `COPYING` with the verbatim GPL-3.0 text.
- [ ] Add `NOTICE` with the content §1 of `AGENTS.md` requires:
  - credit AirScout © DL2ALF as the original work;
  - state that JetSked is a modified, rewritten version (GPL §5a);
  - give the date the rewrite started.
- [ ] Audit the licence of every file in `AirScout/AirScout/wwwroot/`:
  - DL2ALF's own `airscout.*.js` and `scoutbase.*.js` say GPL-3 "or later";
  - every file in `dist/` and every third-party JS/CSS library needs its own
    check.

  Record the results in `THIRD_PARTY.md` before any of it is shipped.
- [ ] Decide on icons and artwork. Upstream `Main.ico`, `plane.png`,
      `airport.png` and `Icons/` have no explicit licence. Either confirm they
      are covered by the GPL, or draw new JetSked artwork.

### Upstream services and data

- [ ] **(human)** Ask DL2ALF or the airscout.eu operators whether JetSked may download
      from the update server (`http://www.airscout.eu/downloads/...`: elevation
      tiles, station data, aircraft data). If not, plan our own data pipeline
      using `tools/`.
- [ ] Check the current status of every upstream download URL. Note which are
      dead (for example `dds.cr.usgs.gov`) and which need HTTPS.
- [ ] Choose the elevation data sources, in case the airscout.eu server is
      unavailable or not allowed. Check each one's licence, attribution and
      redistribution terms, and whether it needs an account:
  - SRTMGL1/SRTMGL3 via NASA Earthdata (login required);
  - ASTER GDEM v3 (Earthdata);
  - GLOBE (NOAA);
  - Copernicus DEM GLO-30/GLO-90 (its own licence).
- [ ] Choose the aircraft and airport reference data sources (ICAO hex →
      registration and type; type → category; airlines; airports). Check each
      licence, for example OurAirports (public domain) and the OpenSky aircraft
      database terms.
- [ ] Privacy review of the station database. It pairs callsigns with
      locations, which is personal data under the GDPR. Cover where the data
      comes from, whether JetSked may redistribute or cache it, and how the
      opt-in location/QRV upload must look (§4.6 of `AGENTS.md`).
- [ ] Review the terms of use of every plane feed (OpenSky, ADSB.one, adsb.lol,
      airplanes.live, ADSBSupport, the binCraft endpoints, the AirScout server).
      Note which need API keys or accounts and which forbid redistribution.
- [ ] Review the usage policies of the OSM, OpenTopoMap and Thunderforest tile
      servers, covering User-Agent, rate limits and attribution. Decide the
      default map provider.

### Reference data for golden tests (needs a human with Windows or Mono)

- [ ] Run upstream AirScout and capture golden values into
      `tests/data/golden/`:
  - [ ] `Propagation.*` maths (EpsilonFromHeights, HeightFromEpsilon,
        ThetaFromHeights, DistanceFromEpsilon, F1Radius, VisibilityDistance)
        over a grid of inputs.
  - [ ] Maidenhead ↔ lat/lon for 4, 6, 8 and 10 character locators, all
        `PositionInRectangle` variants.
  - [ ] Great-circle distance, bearing and intersection points (LatLon).
  - [ ] Elevation path and horizon for 3–5 fixed station pairs per elevation
        model.
  - [ ] Propagation path `min_H` profile for the same pairs and bands.
  - [ ] `GetNearestPlanes` output for a recorded plane snapshot.
- [ ] Obtain sample upstream SQLite databases: a small elevation `.db3` for a
      few squares, plus stations, aircraft and propagation databases. Record
      where each came from and its licence.
- [ ] Record byte-exact Win-Test/AirScout UDP frames for every message type,
      both requests and replies, using upstream or `WinTestSimulator`.
- [ ] Record one sample response from every plane feed into
      `tests/data/feeds/`. Strip personal data and keys.
- [ ] Collect sample upstream settings files, Windows `user.config` (XML) and
      Mono JSON, for the one-time settings import. Strip callsigns and keys.
- [ ] **(human)** Get test credentials for feeds that need them (OpenSky
      client ID and secret) and a Thunderforest API key. Store them as GitHub
      Actions secrets only if a CI job really needs them; unit tests must not.
- [ ] Capture sample responses from every web-server JSON endpoint
      (`/planes.json`, `/nearestplanes.json` and the rest) for API
      compatibility tests.

### Toolchain

- [ ] Confirm the minimum supported distributions (for example Fedora 41+,
      Debian 13, Ubuntu 24.04, Arch). Check that each ships Qt ≥ 6.5 with
      QtHttpServer, hamlib ≥ 4.5, libzip, zstd and SQLite. If a distribution
      lacks QtHttpServer, use the cpp-httplib fallback.
- [ ] Decide between Catch2 v3 and QtTest. `AGENTS.md` allows either; pick one.
- [ ] Decide between Qt Charts (GPL-3 under the Qt open-source licence) and
      QCustomPlot (GPL-3) for the plots.

---

## Stage 1 — Scaffolding

Goal: an empty but complete build that compiles, tests, lints and packages,
with no features yet.

### Build system

- [ ] Root `CMakeLists.txt` with C++20, warning flags (`-Wall -Wextra
      -Wpedantic`, plus `-Werror` in CI), and the `JETSKED_BUILD_GUI`,
      `JETSKED_BUILD_TESTS` and `JETSKED_BUILD_TOOLS` options.
- [ ] `CMakePresets.json` with `debug`, `release`, `relwithdebinfo` and `asan`
      (address + undefined sanitizers) presets, using the Ninja generator.
- [ ] Dependency discovery:
  - Qt6 components: Core, Network, Sql, Widgets, SerialPort, HttpServer, and
    the chosen charts library;
  - hamlib, libzip and zstd via `pkg-config`;
  - SQLite3;
  - the test framework.

  Print a clear error naming the distro package for anything missing.
- [ ] `cmake/` helpers: a `jetsked_add_library()` function that applies the
      common flags, include directories and the logging category.
- [ ] Generate a version header from git describe and the project version.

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
- [ ] Error handling: pick `std::expected` (if the minimum compilers allow) or
      `tl::expected`, and add the alias in `core`.
- [ ] Cancellation: a worker base class for `QThread` with `std::stop_token`
      support.
- [ ] Database: a SQLite connection wrapper with one connection per thread,
      WAL mode, `PRAGMA user_version` and a forward-only migration runner.

### Tests

- [ ] `tests/CMakeLists.txt` with the chosen framework wired into `ctest`.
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
      GPL-3.0-only`.
- [ ] A `.gitignore` covering `build/`, `*.db3`, downloaded zips, tile caches,
      IDE files and `CMakeUserPresets.json`.

### CI (GitHub Actions)

- [ ] `.github/workflows/ci.yml`: build and test on `push` and
      `pull_request`. Use a matrix of Fedora, Debian/Ubuntu and Arch
      containers × GCC and Clang. Check out **without** submodules; the
      upstream reference is never built.
- [ ] Add an `asan` job to `ci.yml` that runs the `asan` preset.
- [ ] `.github/workflows/lint.yml`: clang-format (diff check), clang-tidy and
      `scripts/check-spdx.sh`.
- [ ] Pin every third-party action to a full commit SHA, with the version tag
      in a comment, and set `permissions: contents: read` by default.
- [ ] Cache ccache and dependency downloads between workflow runs.
- [ ] `.github/` housekeeping: issue templates (bug, feature), a PR template
      with a checklist (tests, SPDX header, `TODO.md` updated), and
      `CODEOWNERS`.

### Documentation and packaging stubs

- [ ] `README.md`: what JetSked is, its relation to AirScout, its licence,
      build instructions and dependency package names per distribution.
- [ ] `THIRD_PARTY.md`: a table of every dependency with its licence and
      version.
- [ ] `docs/upstream-deviations.md`: start with the `GetNearestPlanes`
      "far" branch Squint null bug (§4.3 of `AGENTS.md`).
- [ ] Packaging stubs under `packaging/`:
  - a `.desktop` file;
  - AppStream metainfo with the GPL-3.0-only `project_license`;
  - a placeholder icon;
  - a Flatpak manifest skeleton, an RPM spec skeleton, and CPack `.deb`
    settings.
- [ ] A CMake `install()` rules skeleton covering the binaries, the
      `.desktop` file, the metainfo file, icons, and `share/jetsked/`.
