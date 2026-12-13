# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Libraries first (dependency order), then executables.
add_subdirectory(core)
add_subdirectory(elevation)
add_subdirectory(stations)
add_subdirectory(aircraft)
add_subdirectory(adsb)
add_subdirectory(planefeeds)
add_subdirectory(propagation)
add_subdirectory(cat)
add_subdirectory(net)
add_subdirectory(maps)
add_subdirectory(signals)
add_subdirectory(appcore)

add_subdirectory(cli)
if(JETSKED_BUILD_GUI)
    add_subdirectory(app)
endif()
