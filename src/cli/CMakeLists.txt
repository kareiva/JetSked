# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Headless jetsked-cli: path and horizon calculations, server mode (later).
jetsked_add_executable(jetsked-cli
    SOURCES main.cpp aircraft_command.cpp commands.cpp commands.h elevation_command.cpp elevation_context.h propagation_commands.cpp server_command.cpp station_command.cpp
    DEPS JetSked::core JetSked::elevation JetSked::propagation JetSked::stations
         JetSked::aircraft JetSked::planefeeds JetSked::net)
