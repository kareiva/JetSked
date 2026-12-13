# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Propagation paths and horizons.
jetsked_add_library(propagation
    SOURCES path_builder.cpp propagation.cpp propagation_cache.cpp propagation_horizon.cpp
            propagation_path.cpp
    DEPS JetSked::core JetSked::elevation Qt6::Sql)
