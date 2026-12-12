# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# Common compile settings for every JetSked target.
add_library(jetsked_compile_options INTERFACE)
target_compile_options(jetsked_compile_options INTERFACE
    -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
    -Wnon-virtual-dtor -Wold-style-cast -Woverloaded-virtual
    $<$<BOOL:${JETSKED_WERROR}>:-Werror>)
target_compile_definitions(jetsked_compile_options INTERFACE
    QT_NO_KEYWORDS                      # use Q_SIGNALS / Q_SLOTS / Q_EMIT
    QT_NO_CAST_TO_ASCII
    QT_NO_URL_CAST_FROM_STRING
    QT_DISABLE_DEPRECATED_UP_TO=0x060800)

set(_jetsked_forbidden_in_libs Qt6::Gui Qt6::Widgets Qt6::Charts Qt6Keychain::Qt6Keychain)

# jetsked_add_library(<name> SOURCES <files...> [DEPS <targets...>])
#
# Creates the static library target `jetsked_<name>` (alias `JetSked::<name>`):
#  - public headers live in src/<name>/include/jetsked/<name>/
#  - a logging category `jetsked.<name>` is generated as
#    <jetsked/<name>/logging.h> declaring `jetsked_<name>()`
#  - GUI modules (Qt Gui/Widgets/Charts, QtKeychain) are rejected: only the
#    `app` executable may use them (AGENTS.md §3).
function(jetsked_add_library name)
    cmake_parse_arguments(ARG "" "" "SOURCES;DEPS" ${ARGN})

    foreach(_dep IN LISTS ARG_DEPS)
        if(_dep IN_LIST _jetsked_forbidden_in_libs)
            message(FATAL_ERROR "jetsked_${name}: ${_dep} is GUI-only; libraries must not use it")
        endif()
    endforeach()

    set(_gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
    string(TOUPPER "${name}" JETSKED_MODULE_UPPER)
    set(JETSKED_MODULE "${name}")
    configure_file("${PROJECT_SOURCE_DIR}/cmake/templates/logging.h.in"
                   "${_gen}/jetsked/${name}/logging.h" @ONLY)
    configure_file("${PROJECT_SOURCE_DIR}/cmake/templates/logging.cpp.in"
                   "${_gen}/logging_${name}.cpp" @ONLY)

    # Public headers are listed as sources so AUTOMOC sees their Q_OBJECT classes.
    file(GLOB_RECURSE _headers CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h")
    add_library(jetsked_${name} STATIC ${ARG_SOURCES} ${_headers} "${_gen}/logging_${name}.cpp")
    add_library(JetSked::${name} ALIAS jetsked_${name})
    target_include_directories(jetsked_${name}
        PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" "${_gen}")
    target_link_libraries(jetsked_${name}
        PUBLIC Qt6::Core ${ARG_DEPS}
        PRIVATE jetsked_compile_options)
    set_target_properties(jetsked_${name} PROPERTIES POSITION_INDEPENDENT_CODE ON)
endfunction()

# jetsked_add_executable(<name> SOURCES <files...> [DEPS <targets...>])
function(jetsked_add_executable name)
    cmake_parse_arguments(ARG "" "" "SOURCES;DEPS" ${ARGN})
    add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE ${ARG_DEPS} jetsked_compile_options)
endfunction()
