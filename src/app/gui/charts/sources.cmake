# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# Sources of the elevation/propagation chart, added to jetsked_gui:
# target_sources(jetsked_gui PRIVATE ${CMAKE_CURRENT_LIST_DIR}/file.cpp)
target_sources(jetsked_gui PRIVATE ${CMAKE_CURRENT_LIST_DIR}/elevation_chart.cpp
                                   ${CMAKE_CURRENT_LIST_DIR}/tab_action.cpp)
