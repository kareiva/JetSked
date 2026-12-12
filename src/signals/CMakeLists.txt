# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Signal-level database.
jetsked_add_library(signals
    SOURCES signals.cpp
    DEPS JetSked::core Qt6::Sql)
