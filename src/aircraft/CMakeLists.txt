# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Aircraft reference data, positions and nearest-plane logic.
jetsked_add_library(aircraft
    SOURCES aircraft.cpp
    DEPS JetSked::core Qt6::Sql)
