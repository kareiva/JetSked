# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# Included before project(): the version comes from the release tag, never
# from the source tree.
#
#   -DJETSKED_VERSION=X.Y.Z or vX.Y.Z[-<id>]   given by the release workflow
#                                              and the RPM spec (tarballs
#                                              have no git history)
#   otherwise: the newest vX.Y.Z[-<id>] tag reachable in git (read-only)
#   otherwise: 0.0.0 (a shallow clone without tags, e.g. in CI)
#
# Sets _jetsked_project_version (X.Y.Z for project()) and JETSKED_PRERELEASE
# (e.g. rc1 from v0.2.0-rc1; empty for a final release).

set(JETSKED_VERSION "" CACHE STRING "Version to build, X.Y.Z[-<id>] (default: from the newest v* git tag)")

set(_jetsked_ver "${JETSKED_VERSION}")
if(_jetsked_ver STREQUAL "")
    find_package(Git QUIET)
    if(GIT_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" describe --tags --abbrev=0 --match "v[0-9]*"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            OUTPUT_VARIABLE _jetsked_ver
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET)
    endif()
endif()
string(REGEX REPLACE "^v" "" _jetsked_ver "${_jetsked_ver}")

if(_jetsked_ver MATCHES "^([0-9]+\\.[0-9]+\\.[0-9]+)(-([0-9A-Za-z.]+))?$")
    set(_jetsked_project_version "${CMAKE_MATCH_1}")
    set(JETSKED_PRERELEASE "${CMAKE_MATCH_3}")
elseif(_jetsked_ver STREQUAL "")
    set(_jetsked_project_version "0.0.0")
    set(JETSKED_PRERELEASE "")
else()
    message(FATAL_ERROR "JETSKED_VERSION / git tag '${_jetsked_ver}' is not X.Y.Z or X.Y.Z-<id>")
endif()
