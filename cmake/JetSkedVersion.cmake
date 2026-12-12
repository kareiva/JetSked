# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# JETSKED_VERSION       the project version (SemVer), e.g. 0.1.0
# JETSKED_VERSION_FULL  `git describe` output when building from a git checkout,
#                       otherwise the project version. Read-only git use.

set(JETSKED_VERSION "${PROJECT_VERSION}")
set(JETSKED_VERSION_FULL "${PROJECT_VERSION}")

find_package(Git QUIET)
if(GIT_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" describe --tags --dirty --always
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE _jetsked_describe
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE _jetsked_describe_rc)
    if(_jetsked_describe_rc EQUAL 0 AND _jetsked_describe)
        # Untagged history yields a bare hash; keep the SemVer in front.
        if(_jetsked_describe MATCHES "^v[0-9]")
            string(SUBSTRING "${_jetsked_describe}" 1 -1 JETSKED_VERSION_FULL)
        else()
            set(JETSKED_VERSION_FULL "${PROJECT_VERSION}+g${_jetsked_describe}")
        endif()
    endif()
endif()

message(STATUS "JetSked version ${JETSKED_VERSION_FULL}")
