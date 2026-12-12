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

## Contributing

Read [`AGENTS.md`](AGENTS.md): it holds the project rules for humans and
coding agents alike. Every commit needs a `Signed-off-by:` line
(`git commit -s`, the [DCO](https://developercertificate.org/)).

## Licence

JetSked is licensed under the **GPL-3.0-only** (see [`COPYING`](COPYING)). It
is a modified, rewritten version of AirScout © DL2ALF (see
[`NOTICE`](NOTICE)). Third-party components and data are listed in
[`THIRD_PARTY.md`](THIRD_PARTY.md).
