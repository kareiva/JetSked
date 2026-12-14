# Contributing to JetSked

Thanks for helping. Read [`AGENTS.md`](AGENTS.md) first: it holds the project
rules for humans and coding agents alike (licensing, the stack, coding style,
what may and may not be ported from AirScout). UI changes also follow
[`UX.md`](UX.md).

Every commit needs a `Signed-off-by:` line (`git commit -s`, the
[DCO](https://developercertificate.org/)).

## Building

Install the dependencies:

```sh
# Fedora 44+
sudo dnf install cmake ninja-build gcc-c++ pkgconf-pkg-config \
    qt6-qtbase-devel qt6-qthttpserver-devel qt6-qtcharts-devel qt6-qtserialport-devel \
    qtkeychain-qt6-devel hamlib-devel libzip-devel libzstd-devel sqlite-devel catch-devel

# Debian 13
sudo apt install cmake ninja-build g++ pkg-config \
    qt6-base-dev qt6-httpserver-dev qt6-websockets-dev qt6-charts-dev qt6-serialport-dev qtkeychain-qt6-dev \
    libhamlib-dev libzip-dev libzstd-dev libsqlite3-dev libqt6sql6-sqlite catch2
```

On Fedora, Catch2 v3 is `catch-devel`; `catch2-devel` is the old v2.

Build and test:

```sh
cmake --preset relwithdebinfo
cmake --build --preset relwithdebinfo
ctest --preset relwithdebinfo
```

Other presets: `debug`, `release`, `asan` (AddressSanitizer + UBSan) and `ci`
(warnings are errors). Build options: `-DJETSKED_BUILD_GUI=OFF` for a headless
build (`jetsked-cli` only), and `-DJETSKED_BUILD_TESTS=OFF`.

The `asan` preset needs the sanitizer runtime: `libasan` and `libubsan` for
GCC, or configure with `-DCMAKE_CXX_COMPILER=clang++` to use Clang's.

## Before you send a change

- All tests pass (`ctest`). GUI tests run on the `offscreen` platform; no
  display is needed.
- The code is formatted with `clang-format` and clean under `clang-tidy`. Both
  configs are in the repository root. CI runs clang-tidy with warnings as
  errors; locally, run it on many files at once, for example
  `printf '%s\n' FILES | xargs -n 4 -P "$(nproc)" clang-tidy -p build --quiet`.
- New behaviour has a test. A fixed bug has a test that fails without the fix.
- A change from AirScout's behaviour is recorded in
  [`docs/upstream-deviations.md`](docs/upstream-deviations.md).
- Tests never use the network or real credentials, and test data never pairs a
  real call with a position (see [`docs/privacy.md`](docs/privacy.md)).

## Releasing

Releases are built by `.github/workflows/release.yml` when a version tag is
pushed. The tag is the only place the version is written: nothing in the
source tree has to change for a release.

- Tag a commit and push the tag:
  `git tag -a vX.Y.Z -m "JetSked X.Y.Z" && git push origin vX.Y.Z`.
- Or create the release on GitHub's web page with a new `vX.Y.Z` tag: the
  workflow then attaches the packages to that release and keeps its title and
  notes.

The workflow passes the tag's version to CMake (`-DJETSKED_VERSION`) and
rpmbuild, builds and tests a Fedora 44 RPM (from the spec) and a Debian 13
`.deb` (CPack), and attaches `jetsked-X.Y.Z-1.fc44.x86_64.rpm`, the source RPM,
`jetsked_X.Y.Z-1+deb13_amd64.deb`, `SHA256SUMS` and its signature
`SHA256SUMS.asc`, and the public key `RPM-GPG-KEY-jetsked` to the release. The
AppStream metainfo is generated with that version and the commit's date.

A local build takes its version from the newest `v*` tag in git, or from
`-DJETSKED_VERSION=X.Y.Z`; without either it is `0.0.0`.

A tag `vX.Y.Z-<id>` (for example `v0.2.0-rc1`) becomes a GitHub pre-release;
its packages sort before the final `X.Y.Z`. Running the workflow by hand
(`workflow_dispatch`) is a dry run: it uploads the packages as workflow
artifacts and creates no release.

### Signing

The RPM and `SHA256SUMS` are signed with the release key, which lives in the
repository secrets `JETSKED_GPG_PRIVATE_KEY` (armoured) and
`JETSKED_GPG_PASSPHRASE`. A tag build fails without it; a dry run is
unsigned. The public half is [`RPM-GPG-KEY-jetsked`](RPM-GPG-KEY-jetsked) in
the repository root and on every release; the README shows its fingerprint.
If the key is ever replaced, update both.

### Standalone builds

The release workflow also calls `.github/workflows/standalone.yml`, which
builds the x86_64 tarball and AppImage on Debian 13 with the libraries and Qt
plugins bundled. That is why they need glibc 2.41 or newer.

### COPR

The Fedora RPMs are also built in the COPR project `kareiva/jetsked`;
[`COPR.md`](COPR.md) has the steps for each release.
