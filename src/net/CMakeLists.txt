# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Win-Test/AirScout UDP protocol, built-in web server, updaters.
jetsked_add_library(net
    SOURCES net.cpp
    DEPS JetSked::core Qt6::Network Qt6::HttpServer)
