# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Propagation paths and horizons.
jetsked_add_library(propagation
    SOURCES propagation.cpp
    DEPS JetSked::core JetSked::elevation)
