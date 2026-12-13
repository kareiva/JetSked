# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Station and QRV database.
jetsked_add_library(stations
    SOURCES stations.cpp station_db.cpp station_site.cpp
    DEPS JetSked::core JetSked::elevation Qt6::Sql)
