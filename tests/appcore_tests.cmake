# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# Tests added to jetsked_tests: appcore and the core tracking maths.
target_sources(jetsked_tests PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/unit/test_appcore_controllers.cpp
    ${CMAKE_CURRENT_LIST_DIR}/unit/test_appcore_dx_history.cpp
    ${CMAKE_CURRENT_LIST_DIR}/unit/test_appcore_settings_import.cpp
    ${CMAKE_CURRENT_LIST_DIR}/unit/test_appcore_watchlist.cpp
    ${CMAKE_CURRENT_LIST_DIR}/unit/test_track.cpp)
