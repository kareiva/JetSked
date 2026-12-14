# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Widgets shared by the application and the GUI tests. Each part adds its
# sources in its own fragment so the parts can be built independently.
add_library(jetsked_gui STATIC)
add_library(JetSked::gui ALIAS jetsked_gui)
target_include_directories(jetsked_gui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/gui/include)
set_target_properties(jetsked_gui PROPERTIES AUTOMOC ON)
# moc only sees headers that are part of the target
file(GLOB_RECURSE _jetsked_gui_headers CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/gui/include/*.h)
target_sources(jetsked_gui PRIVATE ${_jetsked_gui_headers})
target_link_libraries(jetsked_gui
    PUBLIC JetSked::core JetSked::elevation JetSked::stations JetSked::propagation JetSked::aircraft
           JetSked::planefeeds JetSked::net JetSked::cat JetSked::maps JetSked::appcore
           Qt6::Widgets Qt6::Charts Qt6Keychain::Qt6Keychain
    PRIVATE jetsked_compile_options)
include(${CMAKE_CURRENT_SOURCE_DIR}/gui/map/sources.cmake)     # slippy map (Stage 8)
include(${CMAKE_CURRENT_SOURCE_DIR}/gui/charts/sources.cmake)  # elevation chart (Stage 9)
include(${CMAKE_CURRENT_SOURCE_DIR}/gui/dialogs/sources.cmake) # dialogs and wizard (Stage 9)
include(${CMAKE_CURRENT_SOURCE_DIR}/gui/chat/sources.cmake)    # ON4KST chat tab
include(${CMAKE_CURRENT_SOURCE_DIR}/gui/rotator/sources.cmake) # rotor tracking (rotctld)

jetsked_add_executable(jetsked
    SOURCES main.cpp mainwindow.cpp mainwindow.h
    DEPS JetSked::gui)
# The window icon, also when JetSked runs from the build tree (not
# installed, so the icon theme does not have it).
qt_add_resources(jetsked "jetsked_icons"
    PREFIX "/icons"
    BASE "${PROJECT_SOURCE_DIR}/packaging/icons/hicolor"
    FILES
        "${PROJECT_SOURCE_DIR}/packaging/icons/hicolor/32x32/apps/io.github.kareiva.JetSked.png"
        "${PROJECT_SOURCE_DIR}/packaging/icons/hicolor/64x64/apps/io.github.kareiva.JetSked.png"
        "${PROJECT_SOURCE_DIR}/packaging/icons/hicolor/256x256/apps/io.github.kareiva.JetSked.png")
