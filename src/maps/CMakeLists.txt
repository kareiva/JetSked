# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

jetsked_add_library(maps
    SOURCES maps.cpp provider.cpp tile.cpp tile_cache.cpp tile_fetcher.cpp viewport.cpp
    DEPS JetSked::core Qt6::Network Qt6::Sql)
