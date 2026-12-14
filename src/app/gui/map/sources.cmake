# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# Sources of the slippy map widget, added to jetsked_gui.
target_sources(jetsked_gui PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/map_layers.cpp
    ${CMAKE_CURRENT_LIST_DIR}/plane_tracking.cpp
    ${CMAKE_CURRENT_LIST_DIR}/plane_view.cpp
    ${CMAKE_CURRENT_LIST_DIR}/slippy_map.cpp
    ${CMAKE_CURRENT_LIST_DIR}/tile_decoder.cpp)
