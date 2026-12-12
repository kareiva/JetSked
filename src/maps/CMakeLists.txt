# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Map tile fetching and caching (the map widget lives in app/).
jetsked_add_library(maps
    SOURCES maps.cpp
    DEPS JetSked::core Qt6::Network Qt6::Sql)
