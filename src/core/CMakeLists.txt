# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Shared infrastructure: paths, settings, units, errors, workers, databases,
# logging, version. No GUI dependencies (AGENTS.md §3).
jetsked_add_library(core
    SOURCES core.cpp database.cpp log.cpp paths.cpp settings.cpp worker.cpp
    DEPS Qt6::Sql)

configure_file("${PROJECT_SOURCE_DIR}/cmake/templates/version.h.in"
               "${CMAKE_CURRENT_BINARY_DIR}/generated/jetsked/version.h" @ONLY)
