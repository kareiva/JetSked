# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

include(Catch)

# Shared test helpers: golden-file loader, temporary JetSked home.
add_library(jetsked_testsupport STATIC support/golden.cpp support/golden.h support/mock_http_server.h
    support/mock_rotctld.h support/temp_home.h)
target_include_directories(jetsked_testsupport PUBLIC support)
target_compile_definitions(jetsked_testsupport
    PUBLIC JETSKED_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
target_link_libraries(jetsked_testsupport
    PUBLIC JetSked::core Catch2::Catch2 Qt6::Network
    PRIVATE jetsked_compile_options)

add_executable(jetsked_tests
    unit/test_band.cpp
    unit/test_band_settings_plane.cpp
    unit/test_callsign.cpp
    unit/test_database.cpp
    unit/test_elevation_download.cpp
    unit/test_elevation_path.cpp
    unit/test_elevation_tile.cpp
    unit/test_geo.cpp
    unit/test_golden.cpp
    unit/test_log.cpp
    unit/test_maidenhead.cpp
    unit/test_modules.cpp
    unit/test_paths.cpp
    unit/test_aircraft_db.cpp
    unit/test_nearest_planes.cpp
    unit/test_plane_cache.cpp
    unit/test_plane_checker.cpp
    unit/test_plane_tracker.cpp
    unit/test_rotator.cpp
    unit/test_position_db.cpp
    unit/test_readsb_feed.cpp
    unit/test_online_feeds.cpp
    unit/test_wintest_message.cpp
    unit/test_wintest_dispatcher.cpp
    unit/test_kst_chat.cpp
    unit/test_nearest_service.cpp
    unit/test_propagation_cache.cpp
    unit/test_propagation_horizon.cpp
    unit/test_propagation_math.cpp
    unit/test_propagation_path.cpp
    unit/test_station_db.cpp
    unit/test_settings.cpp
    unit/test_units.cpp
    unit/test_worker.cpp
    main.cpp)
include(${CMAKE_CURRENT_SOURCE_DIR}/web_tests.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/maps_tests.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/appcore_tests.cmake)

target_link_libraries(jetsked_tests PRIVATE
    jetsked_testsupport
    JetSked::core JetSked::elevation JetSked::stations JetSked::aircraft
    JetSked::adsb JetSked::planefeeds JetSked::propagation JetSked::cat
    JetSked::net JetSked::maps JetSked::signals JetSked::appcore
    Catch2::Catch2
    jetsked_compile_options)

# Catch2 < 3.16 expands __COUNTER__ in our TEST_CASEs; Clang >= 22 flags it under -Wpedantic.
include(CheckCXXCompilerFlag)
# Probe the positive form: GCC silently accepts any unknown -Wno-*.
check_cxx_compiler_flag(-Wc2y-extensions JETSKED_HAVE_WC2Y_EXTENSIONS)
add_library(jetsked_test_options INTERFACE)
if(JETSKED_HAVE_WC2Y_EXTENSIONS)
    target_compile_options(jetsked_test_options INTERFACE -Wno-c2y-extensions)
endif()
# Linked after jetsked_compile_options so the -Wno comes after -Wpedantic (Clang is order-sensitive).
target_link_libraries(jetsked_testsupport PRIVATE jetsked_test_options)
target_link_libraries(jetsked_tests PRIVATE jetsked_test_options)

catch_discover_tests(jetsked_tests
    PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The CLI must start and print its version.
add_test(NAME cli.version COMMAND jetsked-cli --version)
set_tests_properties(cli.version PROPERTIES PASS_REGULAR_EXPRESSION "jetsked-cli ${PROJECT_VERSION}")

# CLI subcommands: output format and C-locale numbers.
add_test(NAME cli.loc.locator COMMAND jetsked-cli loc jo50VS)
set_tests_properties(cli.loc.locator PROPERTIES PASS_REGULAR_EXPRESSION
    "locator:  JO50vs\ncentre:   50\\.770833 11\\.791667\nbounds:   50\\.750000 11\\.750000 50\\.791667 11\\.833333")
add_test(NAME cli.loc.position COMMAND jetsked-cli loc 54.6872 25.2797 4)
set_tests_properties(cli.loc.position PROPERTIES PASS_REGULAR_EXPRESSION "locator:  KO24pq[0-9][0-9]\n")
add_test(NAME cli.loc.negative COMMAND jetsked-cli loc -33.8688 151.2093)
set_tests_properties(cli.loc.negative PROPERTIES PASS_REGULAR_EXPRESSION "locator:  QF56od\n")
add_test(NAME cli.qrb COMMAND jetsked-cli qrb 54.6872,25.2797 52.52,13.405)
set_tests_properties(cli.qrb PROPERTIES PASS_REGULAR_EXPRESSION "distance: 818\\.5 km\nbearing:  257\\.7 deg")
add_test(NAME cli.loc.invalid COMMAND jetsked-cli loc SS00)
set_tests_properties(cli.loc.invalid PROPERTIES WILL_FAIL TRUE)

# elevation: with an empty JetSked home there is no data yet; the CLI says so
# instead of silently answering 0 m. Never touches the network.
set(_cli_home "${CMAKE_CURRENT_BINARY_DIR}/cli-home-empty")
add_test(NAME cli.elevation.at.nodata COMMAND jetsked-cli elevation at 54.68 25.28)
set_tests_properties(cli.elevation.at.nodata PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_cli_home}"
    PASS_REGULAR_EXPRESSION "no glo90 data yet")
add_test(NAME cli.elevation.fetch.badbox COMMAND jetsked-cli elevation fetch --bbox 55,25,54,26)
set_tests_properties(cli.elevation.fetch.badbox PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_cli_home}"
    PASS_REGULAR_EXPRESSION "invalid --bbox")
add_test(NAME cli.elevation.http.mirror
    COMMAND jetsked-cli elevation fetch --bbox 54,25,55,26 --mirror http://example.org/v1/)
set_tests_properties(cli.elevation.http.mirror PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_cli_home}"
    PASS_REGULAR_EXPRESSION "must be an https URL")
add_test(NAME cli.elevation.path.nodata COMMAND jetsked-cli elevation path --my KO24pq --dx JO62qm)
set_tests_properties(cli.elevation.path.nodata PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_cli_home}"
    PASS_REGULAR_EXPRESSION "no glo90 data yet")
add_test(NAME cli.elevation.path.usage COMMAND jetsked-cli elevation path --my KO24pq)
set_tests_properties(cli.elevation.path.usage PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_cli_home}"
    PASS_REGULAR_EXPRESSION "usage: jetsked-cli elevation path")
add_test(NAME cli.elevation.path.badpos COMMAND jetsked-cli elevation path --my KO24pq --dx ZZ99)
set_tests_properties(cli.elevation.path.badpos PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_cli_home}"
    PASS_REGULAR_EXPRESSION "cannot read position 'ZZ99'")
add_test(NAME cli.elevation.path.badformat
    COMMAND jetsked-cli elevation path --my KO24pq --dx JO62qm --format xml)
set_tests_properties(cli.elevation.path.badformat PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_cli_home}"
    PASS_REGULAR_EXPRESSION "usage: jetsked-cli elevation path")

# path and horizon: argument checks and the no-data message; never touch the network.
add_test(NAME cli.path.usage COMMAND jetsked-cli path --my JO50 --band 144)
set_tests_properties(cli.path.usage PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_cli_home}" PASS_REGULAR_EXPRESSION "usage: jetsked-cli path")
add_test(NAME cli.path.badband COMMAND jetsked-cli path --my JO50 --dx JN59 --band 999)
set_tests_properties(cli.path.badband PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_cli_home}" PASS_REGULAR_EXPRESSION "usage: jetsked-cli path")
add_test(NAME cli.path.nodata COMMAND jetsked-cli path --my JO50 --dx JN59 --band 144)
set_tests_properties(cli.path.nodata PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_cli_home}" PASS_REGULAR_EXPRESSION "no glo90 data yet")
add_test(NAME cli.horizon.usage COMMAND jetsked-cli horizon --band 432)
set_tests_properties(cli.horizon.usage PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_cli_home}" PASS_REGULAR_EXPRESSION "usage: jetsked-cli horizon")
add_test(NAME cli.horizon.nodata COMMAND jetsked-cli horizon --loc KO24pq --band 432)
set_tests_properties(cli.horizon.nodata PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_cli_home}" PASS_REGULAR_EXPRESSION "no glo90 data yet")

# station: the Stage 5 exit check, in its own home so the tests do not share a database.
set(_station_home "${CMAKE_CURRENT_BINARY_DIR}/cli-station-home")
add_test(NAME cli.station.clean COMMAND ${CMAKE_COMMAND} -E rm -rf "${_station_home}")
add_test(NAME cli.station.set COMMAND jetsked-cli station set XX0AAA --loc JO50vs --band 144 --height 10)
add_test(NAME cli.station.get COMMAND jetsked-cli station get XX0AAA)
add_test(NAME cli.station.missing COMMAND jetsked-cli station get XX9ZZZ)
set_tests_properties(cli.station.set cli.station.get cli.station.missing PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_station_home}")
set_tests_properties(cli.station.clean PROPERTIES FIXTURES_SETUP station_db)
set_tests_properties(cli.station.set PROPERTIES FIXTURES_REQUIRED station_db FIXTURES_SETUP station_row
    PASS_REGULAR_EXPRESSION "saved XX0AAA at JO50VS")
set_tests_properties(cli.station.get PROPERTIES FIXTURES_REQUIRED station_row
    PASS_REGULAR_EXPRESSION "locator: +JO50VS.*144M +antenna 10.0 m")
set_tests_properties(cli.station.missing PROPERTIES FIXTURES_REQUIRED station_db
    PASS_REGULAR_EXPRESSION "XX9ZZZ is not in the station database")

# aircraft: lookups in an empty home and argument checks; never touch the network.
set(_aircraft_home "${CMAKE_CURRENT_BINARY_DIR}/cli-aircraft-home")
add_test(NAME cli.aircraft.lookup.missing COMMAND jetsked-cli aircraft lookup A00001)
set_tests_properties(cli.aircraft.lookup.missing PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_aircraft_home}"
    PASS_REGULAR_EXPRESSION "A00001 is not in the aircraft database")
add_test(NAME cli.aircraft.lookup.badhex COMMAND jetsked-cli aircraft lookup XYZ)
set_tests_properties(cli.aircraft.lookup.badhex PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_aircraft_home}"
    PASS_REGULAR_EXPRESSION "not a 6-digit ICAO hex address")
add_test(NAME cli.aircraft.fetch.http COMMAND jetsked-cli aircraft fetch-tar1090db --url http://example.org/a.csv.gz)
set_tests_properties(cli.aircraft.fetch.http PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_aircraft_home}"
    PASS_REGULAR_EXPRESSION "must be an https URL")
add_test(NAME cli.aircraft.usage COMMAND jetsked-cli aircraft)
set_tests_properties(cli.aircraft.usage PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_aircraft_home}"
    PASS_REGULAR_EXPRESSION "usage: jetsked-cli aircraft")

add_test(NAME cli.server.usage COMMAND jetsked-cli server --bogus)
set_tests_properties(cli.server.usage PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_cli_home}" PASS_REGULAR_EXPRESSION "usage: jetsked-cli server")
add_test(NAME cli.server.badfeed COMMAND jetsked-cli server --feed opensky=https://example.invalid/)
set_tests_properties(cli.server.badfeed PROPERTIES
    ENVIRONMENT "JETSKED_HOME=${_cli_home}" PASS_REGULAR_EXPRESSION "unsupported feed")

# The cli.* tests share test homes and create databases in them; running two
# at once races on the first migration. Serialise them.
get_property(_jetsked_all_tests DIRECTORY PROPERTY TESTS)
foreach(_t IN LISTS _jetsked_all_tests)
    if(_t MATCHES "^cli\\.")
        set_tests_properties(${_t} PROPERTIES RESOURCE_LOCK jetsked_cli_home)
    endif()
endforeach()

# Widget tests (offscreen), only with the GUI.
if(JETSKED_BUILD_GUI)
    add_executable(jetsked_gui_tests gui/gui_main.cpp)
    target_link_libraries(jetsked_gui_tests PRIVATE jetsked_testsupport JetSked::gui Catch2::Catch2
                                                    jetsked_compile_options jetsked_test_options)
    include(${CMAKE_CURRENT_SOURCE_DIR}/gui/map_tests.cmake)
    include(${CMAKE_CURRENT_SOURCE_DIR}/gui/dialogs_tests.cmake)
    catch_discover_tests(jetsked_gui_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
