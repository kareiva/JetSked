# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

cmake_minimum_required(VERSION 3.24)

# the version comes from the release tag (cmake/JetSkedResolveVersion.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/JetSkedResolveVersion.cmake)

project(JetSked
    VERSION ${_jetsked_project_version}
    DESCRIPTION "Aircraft-scatter propagation prediction for amateur radio"
    HOMEPAGE_URL "https://github.com/kareiva/JetSked"
    LANGUAGES CXX)

option(JETSKED_BUILD_GUI   "Build the Qt Widgets application (jetsked)" ON)
option(JETSKED_BUILD_TESTS "Build the unit tests"                       ON)
option(JETSKED_BUILD_TOOLS "Build the developer tools in tools/"        OFF)
option(JETSKED_WERROR      "Treat compiler warnings as errors (CI)"     OFF)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTOMOC ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(GNUInstallDirs)
include(JetSkedDependencies)
include(JetSkedVersion)
include(JetSkedHelpers)

add_subdirectory(src)

if(JETSKED_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(JETSKED_BUILD_TOOLS)
    add_subdirectory(tools)
endif()

include(JetSkedInstall)
include(JetSkedPackaging)
