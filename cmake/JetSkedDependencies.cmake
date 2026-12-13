# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# Finds every external dependency and fails with the distro package name to
# install. Supported targets: Fedora 44+ and Debian 13 (docs/toolchain.md).

find_package(PkgConfig QUIET)

# _jetsked_missing(<what> <fedora-pkg> <debian-pkg>)
function(_jetsked_missing what fedora debian)
    message(FATAL_ERROR
        "${what} not found.\n"
        "  Fedora: sudo dnf install ${fedora}\n"
        "  Debian: sudo apt install ${debian}")
endfunction()

if(NOT PkgConfig_FOUND)
    _jetsked_missing("pkg-config" "pkgconf-pkg-config" "pkg-config")
endif()

# --- Qt 6 -------------------------------------------------------------------
set(_jetsked_qt_components Core Network Sql SerialPort HttpServer)
if(JETSKED_BUILD_GUI)
    list(APPEND _jetsked_qt_components Gui Widgets Charts)
endif()

find_package(Qt6 6.5 QUIET COMPONENTS ${_jetsked_qt_components})
foreach(_c IN LISTS _jetsked_qt_components)
    if(NOT TARGET Qt6::${_c})
        set(_fedora "qt6-qtbase-devel")
        set(_debian "qt6-base-dev")
        if(_c STREQUAL "SerialPort")
            set(_fedora "qt6-qtserialport-devel")
            set(_debian "qt6-serialport-dev")
        elseif(_c STREQUAL "HttpServer")
            set(_fedora "qt6-qthttpserver-devel")
            set(_debian "qt6-httpserver-dev qt6-websockets-dev")
        elseif(_c STREQUAL "Charts")
            set(_fedora "qt6-qtcharts-devel")
            set(_debian "qt6-charts-dev")
        endif()
        _jetsked_missing("Qt6 ${_c} (>= 6.5)" "${_fedora}" "${_debian}")
    endif()
endforeach()

if(JETSKED_BUILD_GUI)
    find_package(Qt6Keychain QUIET)
    if(NOT TARGET Qt6Keychain::Qt6Keychain)
        _jetsked_missing("QtKeychain for Qt 6" "qtkeychain-qt6-devel" "qtkeychain-qt6-dev")
    endif()
endif()

# --- pkg-config libraries ----------------------------------------------------
pkg_check_modules(HAMLIB QUIET IMPORTED_TARGET hamlib>=4.5)
if(NOT HAMLIB_FOUND)
    _jetsked_missing("hamlib (>= 4.5)" "hamlib-devel" "libhamlib-dev")
endif()

# zlib: gunzip of the opt-in tar1090-db download (libzip needs it anyway).
find_package(ZLIB QUIET)
if(NOT ZLIB_FOUND)
    _jetsked_missing("zlib" "zlib-ng-compat-devel" "zlib1g-dev")
endif()

pkg_check_modules(LIBZIP QUIET IMPORTED_TARGET libzip)
if(NOT LIBZIP_FOUND)
    _jetsked_missing("libzip" "libzip-devel" "libzip-dev")
endif()

pkg_check_modules(ZSTD QUIET IMPORTED_TARGET libzstd)
if(NOT ZSTD_FOUND)
    _jetsked_missing("zstd" "libzstd-devel" "libzstd-dev")
endif()

find_package(SQLite3 QUIET)
if(NOT SQLite3_FOUND)
    _jetsked_missing("SQLite 3" "sqlite-devel" "libsqlite3-dev")
endif()

# --- tests -------------------------------------------------------------------
if(JETSKED_BUILD_TESTS)
    find_package(Catch2 3 QUIET)
    if(NOT TARGET Catch2::Catch2WithMain)
        # Fedora: catch-devel is Catch2 v3; catch2-devel is still v2.
        _jetsked_missing("Catch2 v3" "catch-devel" "catch2")
    endif()
endif()
