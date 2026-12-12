# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

include(Catch)

# Shared test helpers: golden-file loader, temporary JetSked home.
add_library(jetsked_testsupport STATIC support/golden.cpp support/golden.h support/temp_home.h)
target_include_directories(jetsked_testsupport PUBLIC support)
target_compile_definitions(jetsked_testsupport
    PUBLIC JETSKED_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
target_link_libraries(jetsked_testsupport
    PUBLIC JetSked::core Catch2::Catch2
    PRIVATE jetsked_compile_options)

add_executable(jetsked_tests
    unit/test_database.cpp
    unit/test_golden.cpp
    unit/test_log.cpp
    unit/test_modules.cpp
    unit/test_paths.cpp
    unit/test_settings.cpp
    unit/test_units.cpp
    unit/test_worker.cpp
    main.cpp)
target_link_libraries(jetsked_tests PRIVATE
    jetsked_testsupport
    JetSked::core JetSked::elevation JetSked::stations JetSked::aircraft
    JetSked::adsb JetSked::planefeeds JetSked::propagation JetSked::cat
    JetSked::net JetSked::maps JetSked::signals
    Catch2::Catch2
    jetsked_compile_options)

catch_discover_tests(jetsked_tests
    PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The CLI must start and print its version.
add_test(NAME cli.version COMMAND jetsked-cli --version)
set_tests_properties(cli.version PROPERTIES PASS_REGULAR_EXPRESSION "jetsked-cli ${PROJECT_VERSION}")
