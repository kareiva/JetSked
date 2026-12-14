# Toolchain availability

Checked on 2026-12-12 against the distribution package indexes: Fedora mdapi
for `f44`, and Debian madison for `trixie`. Both supported targets meet every
minimum in `AGENTS.md`.

| Need (minimum) | Fedora 44 package | Version | Debian 13 package | Version |
|---|---|---|---|---|
| Qt ≥ 6.5 (base) | `qt6-qtbase-devel` | 6.11.3 | `qt6-base-dev` | 6.8.2 |
| QtHttpServer | `qt6-qthttpserver-devel` | 6.11.3 | `qt6-httpserver-dev` | 6.8.2 |
| QtWebSockets (needed by QtHttpServer's CMake config) | pulled in by `qt6-qthttpserver-devel` | — | **`qt6-websockets-dev`**, install explicitly | 6.8.2 |
| Qt Charts | `qt6-qtcharts-devel` | 6.11.3 | `qt6-charts-dev` | 6.8.2 |
| QtSerialPort | `qt6-qtserialport-devel` | 6.11.3 | `qt6-serialport-dev` | 6.8.2 |
| QtKeychain (Qt 6) | `qtkeychain-qt6-devel` | 0.16.0 | `qtkeychain-qt6-dev` | 0.15.0 |
| hamlib ≥ 4.5 | `hamlib-devel` | 4.6.5 | `libhamlib-dev` | 4.6.2 |
| libzip | `libzip-devel` | 1.11.4 | `libzip-dev` | 1.11.3 |
| zstd | `libzstd-devel` | 1.6.0 | `libzstd-dev` | 1.5.7 |
| SQLite 3 | `sqlite-devel` | 3.51.2 | `libsqlite3-dev` | 3.46.1 |
| Catch2 v3 | **`catch-devel`** | 3.13.0 | `catch2` | 3.7.1 |
| CMake ≥ 3.24 | `cmake` | 4.3.0 | `cmake` | 3.31.6 |
| GCC ≥ 14 | `gcc` | 16.0.1 | `gcc` | 14.2.0 |
| Clang ≥ 19 | `clang` | 22.1.8 | `clang` | 19 |

## Gotchas

- **Debian's `qt6-httpserver-dev` does not depend on `qt6-websockets-dev`**,
  but its CMake config (`Qt6HttpServerDependencies.cmake`) requires Qt
  WebSockets. Without it, `find_package(Qt6 COMPONENTS HttpServer)` fails.
  Install both. (Found by the first Debian 13 CI run, 2026-12-12.)
- **Fedora's Catch2 v3 is `catch-devel`.** `catch2-devel` on Fedora 44 is
  still Catch2 **2.13**. The CI and `CONTRIBUTING.md` must install `catch-devel`.
- **CMake 4 on Fedora.** CMake 4 dropped compatibility with
  `cmake_minimum_required` versions below 3.5. Our `3.24` minimum is
  unaffected. Avoid third-party `FetchContent` projects that declare an
  older minimum.
- **C++23** (decided 2026-12-12). Debian 13's GCC 14 and Clang 19 with
  libstdc++ 14 set the feature floor. `std::expected` is available.
  `std::print` and `import std` are not reliable there, so don't use them.
- **The lowest Qt is Debian's 6.8.** Fedora is on 6.11. Write code against Qt
  6.8 APIs and test on Debian in CI.
- **Debian `qtkeychain-qt6-dev` is 0.15.** That is fine for the
  read/write/delete password API we need.
