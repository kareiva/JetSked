# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# The Qt Widgets application. The only target allowed to use GUI modules.
jetsked_add_executable(jetsked
    SOURCES main.cpp mainwindow.cpp mainwindow.h
    DEPS JetSked::core Qt6::Widgets Qt6::Charts Qt6Keychain::Qt6Keychain)
