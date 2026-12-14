# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# Tests added to jetsked_gui_tests: charts, dialogs, wizard:
# target_sources(<target> PRIVATE ${CMAKE_CURRENT_LIST_DIR}/unit/test_x.cpp)
target_sources(jetsked_gui_tests PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/unit/test_dialogs.cpp
    ${CMAKE_CURRENT_LIST_DIR}/unit/test_elevation_chart.cpp
    ${CMAKE_CURRENT_LIST_DIR}/unit/test_first_run_wizard.cpp
    ${CMAKE_CURRENT_LIST_DIR}/unit/test_kst_chat_widget.cpp
    ${CMAKE_CURRENT_LIST_DIR}/unit/test_rotator_gui.cpp)
