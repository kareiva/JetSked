# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# Sources of the dialogs and first-run wizard, added to jetsked_gui:
# target_sources(jetsked_gui PRIVATE ${CMAKE_CURRENT_LIST_DIR}/file.cpp)
target_sources(jetsked_gui PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/about_dialog.cpp
    ${CMAKE_CURRENT_LIST_DIR}/disclaimer_dialog.cpp
    ${CMAKE_CURRENT_LIST_DIR}/first_run_wizard.cpp
    ${CMAKE_CURRENT_LIST_DIR}/horizon_dialog.cpp
    ${CMAKE_CURRENT_LIST_DIR}/options_dialog.cpp
    ${CMAKE_CURRENT_LIST_DIR}/secret_store.cpp
    ${CMAKE_CURRENT_LIST_DIR}/station_dialog.cpp)
