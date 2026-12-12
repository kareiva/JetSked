# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Plane feeds behind the IPlaneFeed interface.
jetsked_add_library(planefeeds
    SOURCES planefeeds.cpp
    DEPS JetSked::core JetSked::aircraft JetSked::adsb Qt6::Network PkgConfig::ZSTD)
