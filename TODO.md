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
  - enable Dependabot for GitHub Actions versions;
  - enforce DCO sign-off, through the DCO GitHub App or a required check.

### Upstream services and data

- [ ] **(human)** Ask DL2ALF or the airscout.eu operators about the update
      server. Facts for the conversation are in `docs/data-sources.md` §1 and
      §4:
  - the elevation tile zips download over plain HTTP without registration;
  - the station-data zips are password-protected behind the
    `register.php`/`getkey.php` handshake;
  - the site has no HTTPS.

  Ask whether JetSked may download the tiles and station data, and whether
  an HTTPS endpoint could be offered.
- [ ] **(human)** Choose where JetSked hosts its preprocessed elevation tiles
      (GLOBE, Copernicus GLO-90/GLO-30), for example GitHub Releases or an
      object-storage bucket. It needs HTTPS, enough storage for the GLO-30
      tile set, and room for the Copernicus notices. Milestone 2
      (elevation) depends on it.

- [ ] Hand-make test fixtures in `tests/data/feeds/` for the remaining feed
      formats:
  - readsb, dump1090 and tar1090 `aircraft.json`;
  - VRS `AircraftList.json`;
  - Beast binary and AVR raw frames;
  - the upstream AirScoutServer `planes.json`;
  - an OpenSky `states/all` mock.

  Build each from the format docs listed in `docs/plane-feeds.md`. Never use
  recorded OpenSky, ADSBOne or airplanes.live data. An adsb.lol fixture is
  already recorded.

### Reference data for golden tests (human runs AirScout under Mono, on demand)

Ask the human when one of these is needed; give the exact inputs to run and
the output format wanted. Agents never install or run Mono.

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
      where each came from and its licence. The stations sample must follow
      the outcome of the station-database privacy review: use fake callsigns
      or anonymise it.
- [ ] Record byte-exact Win-Test/AirScout UDP frames for every message type,
      both requests and replies, using upstream or `WinTestSimulator`.
- [ ] Collect sample upstream settings files, Windows `user.config` (XML) and
      Mono JSON, for the one-time settings import. Strip callsigns and keys.
- [ ] Capture sample responses from every web-server JSON endpoint
      (`/planes.json`, `/nearestplanes.json` and the rest) for API
      compatibility tests.

### Toolchain

- [ ] **(human)** Decide between C++20 with `tl::expected`, and C++23 with
      `std::expected`. Both distributions support C++23 (GCC 14 / Clang 19
      and up); see `docs/toolchain.md`.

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
- [ ] Error handling: pick `std::expected` (if the minimum compilers allow) or
      `tl::expected`, and add the alias in `core`.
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
