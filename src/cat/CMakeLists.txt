# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Rig (CAT) and rotator control via hamlib.
jetsked_add_library(cat
    SOURCES cat.cpp rotator_policy.cpp rotctld_client.cpp
    DEPS JetSked::core Qt6::SerialPort Qt6::Network PkgConfig::HAMLIB)
