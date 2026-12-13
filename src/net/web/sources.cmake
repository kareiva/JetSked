# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# Sources of the built-in web server, added to jetsked_net.
target_sources(jetsked_net PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/endpoints.cpp
    ${CMAKE_CURRENT_LIST_DIR}/endpoints.h
    ${CMAKE_CURRENT_LIST_DIR}/settings_template.cpp
    ${CMAKE_CURRENT_LIST_DIR}/web_server.cpp)
