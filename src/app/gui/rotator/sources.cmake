# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# Rotor tracking (hamlib rotctld), added to jetsked_gui.
target_sources(jetsked_gui PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/rotator_controller.cpp)
