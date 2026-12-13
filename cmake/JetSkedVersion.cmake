# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# JETSKED_VERSION_NUMBER  the project version X.Y.Z, from the release tag
#                         (cmake/JetSkedResolveVersion.cmake)
# JETSKED_VERSION_FULL    X.Y.Z[-<id>]; without -DJETSKED_VERSION, `git
#                         describe` of the checkout. Read-only git use.
# JETSKED_RELEASE_DATE    YYYY-MM-DD of the build's commit (or today, UTC)

set(JETSKED_VERSION_NUMBER "${PROJECT_VERSION}")
set(JETSKED_VERSION_FULL "${PROJECT_VERSION}")
if(JETSKED_PRERELEASE)
    set(JETSKED_VERSION_FULL "${PROJECT_VERSION}-${JETSKED_PRERELEASE}")
endif()
string(TIMESTAMP JETSKED_RELEASE_DATE "%Y-%m-%d" UTC)

find_package(Git QUIET)
if(GIT_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" describe --tags --dirty --always
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE _jetsked_describe
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE _jetsked_describe_rc)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" log -1 --format=%cs
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE _jetsked_date
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    if(_jetsked_date MATCHES "^[0-9]+-[0-9]+-[0-9]+$")
        set(JETSKED_RELEASE_DATE "${_jetsked_date}")
    endif()
    # an explicit -DJETSKED_VERSION (release builds) is the full version
    if(JETSKED_VERSION STREQUAL "" AND _jetsked_describe_rc EQUAL 0 AND _jetsked_describe)
        # Untagged history yields a bare hash; keep the SemVer in front.
        if(_jetsked_describe MATCHES "^v[0-9]")
            string(SUBSTRING "${_jetsked_describe}" 1 -1 JETSKED_VERSION_FULL)
        else()
            set(JETSKED_VERSION_FULL "${PROJECT_VERSION}+g${_jetsked_describe}")
        endif()
    endif()
endif()

message(STATUS "JetSked version ${JETSKED_VERSION_FULL}")
