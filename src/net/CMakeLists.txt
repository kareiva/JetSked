# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

jetsked_add_library(net
    SOURCES
        net.cpp
        nearest_service.cpp
        wintest/message.cpp
        wintest/dispatcher.cpp
        wintest/server.cpp
        kst/protocol.cpp
        kst/roster.cpp
        kst/client.cpp
    DEPS JetSked::core JetSked::elevation JetSked::stations JetSked::propagation JetSked::aircraft
         Qt6::Network Qt6::HttpServer)

# The built-in web server adds its sources here (owned by the web server work).
include(${CMAKE_CURRENT_SOURCE_DIR}/web/sources.cmake)
