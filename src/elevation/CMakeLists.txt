# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Elevation tiles (.jskt), elevation paths and horizons.
jetsked_add_library(elevation
    SOURCES downloader.cpp elevation.cpp elevation_path.cpp local_obstruction.cpp manifest.cpp model.cpp tile.cpp
        tile_store.cpp
    DEPS JetSked::core PkgConfig::ZSTD Qt6::Network)
