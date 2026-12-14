# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# Slippy map widget tests, added to jetsked_gui_tests.
target_sources(jetsked_gui_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/unit/test_slippy_map.cpp
                                         ${CMAKE_CURRENT_LIST_DIR}/unit/test_plane_view.cpp
                                         ${CMAKE_CURRENT_LIST_DIR}/unit/test_plane_tracking.cpp)
