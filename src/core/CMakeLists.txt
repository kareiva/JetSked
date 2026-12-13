# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Shared infrastructure: paths, settings, units, errors, workers, databases,
# logging, version. No GUI dependencies (AGENTS.md §3).
jetsked_add_library(core
    SOURCES band.cpp band_settings.cpp callsign.cpp core.cpp database.cpp geo.cpp log.cpp maidenhead.cpp paths.cpp
            plane.cpp propagation_math.cpp settings.cpp track.cpp worker.cpp
    DEPS Qt6::Sql)

configure_file("${PROJECT_SOURCE_DIR}/cmake/templates/version.h.in"
               "${CMAKE_CURRENT_BINARY_DIR}/generated/jetsked/version.h" @ONLY)
