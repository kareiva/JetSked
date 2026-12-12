# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Mode-S / ADS-B decoder (port of LibADSB).
jetsked_add_library(adsb
    SOURCES adsb.cpp
    DEPS JetSked::core)
