# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Aircraft reference data, plane checks, the live plane cache, position
# history and the nearest-plane calculation.
jetsked_add_library(aircraft
    SOURCES aircraft.cpp
            aircraft_db.cpp
            nearest_planes.cpp
            plane_cache.cpp
            plane_checker.cpp
            plane_tracker.cpp
            position_db.cpp
            tar1090_db.cpp
    DEPS JetSked::core JetSked::propagation Qt6::Sql Qt6::Network ZLIB::ZLIB)
