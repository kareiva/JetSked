# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Non-widget application logic pulled out of MapDlg.cs (controllers,
# watch list, settings import), testable without a display.
jetsked_add_library(appcore
    SOURCES dx_history.cpp path_controller.cpp plane_controller.cpp settings_import.cpp watchlist.cpp
    DEPS JetSked::core JetSked::elevation JetSked::stations JetSked::propagation JetSked::aircraft
         JetSked::planefeeds JetSked::net)
