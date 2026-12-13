# JetSked

JetSked predicts **aircraft-scatter propagation** for VHF, UHF and microwave
amateur radio: it shows which aircraft can reflect a signal between two
stations, and when. It is a native Linux rewrite of
[AirScout](https://github.com/dl2alf/AirScout) by DL2ALF, written in C++23 and
Qt 6. There is no Mono, .NET or Wine anywhere.

**Status: early development (0.1.0).** The project builds and tests, but it
does nothing useful yet. See [`TODO.md`](TODO.md) for the work plan.

## Supported systems

Fedora 44 and newer, and Debian 13 (trixie). Other distributions may work but
are not tested.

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
`jetsked_X.Y.Z-1+deb13_amd64.deb` and `SHA256SUMS` to the release. The
AppStream metainfo is generated with that version and the commit's date.

A local build takes its version from the newest `v*` tag in git, or from
`-DJETSKED_VERSION=X.Y.Z`; without either it is `0.0.0`.

A tag `vX.Y.Z-<id>` (for example `v0.2.0-rc1`) becomes a GitHub pre-release;
its packages sort before the final `X.Y.Z`. Running the workflow by hand
(`workflow_dispatch`) is a dry run: it uploads the packages as workflow
artifacts and creates no release.

## Standalone package

Each release also has a standalone x86_64 build for other Linux
distributions, with its libraries and Qt plugins bundled. It needs glibc 2.41
or newer (Debian 13's) and the system's X11 or Wayland, fontconfig and D-Bus.

- `jetsked-X.Y.Z-x86_64.tar.gz`: extract it and run `bin/jetsked` or
  `bin/jetsked-cli` from the extracted directory.
- `JetSked-X.Y.Z-x86_64.AppImage`: `chmod +x` it and run it; it starts the
  GUI. For `jetsked-cli`, use the tarball.

These are built by `.github/workflows/standalone.yml`, which the release
workflow calls.

## Where JetSked keeps its files

| What | Where |
|---|---|
| Settings | `~/.config/jetsked/jetsked.ini` |
| Databases, elevation tiles | `~/.local/share/jetsked/` |
| Map tiles, downloads | `~/.cache/jetsked/` |
| Logs | `~/.local/state/jetsked/log/` |

The `XDG_*_HOME` variables move these. Setting `JETSKED_HOME=DIR` puts
everything under one directory instead. `jetsked-cli --paths` prints the
directories in use.

## Network use

JetSked contacts no server on its own. Every network feature is listed with
its destination in [`docs/privacy.md`](docs/privacy.md).

The ON4KST chat tab connects to `www.on4kst.org` only when you press Connect.
It sends your ON4KST call, your password and your messages **unencrypted**,
because ON4KST offers no TLS.

## Contributing

Read [`AGENTS.md`](AGENTS.md): it holds the project rules for humans and
coding agents alike. Every commit needs a `Signed-off-by:` line
(`git commit -s`, the [DCO](https://developercertificate.org/)).

## Licence

JetSked is licensed under the **GPL-3.0-only** (see [`COPYING`](COPYING)). It
is a modified, rewritten version of AirScout © DL2ALF (see
[`NOTICE`](NOTICE)). Third-party components and data are listed in
[`THIRD_PARTY.md`](THIRD_PARTY.md).
