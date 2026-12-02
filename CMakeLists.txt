# Copyright (c) 2026 Ian Pike.
# SPDX-License-Identifier: LicenseRef-Azoth-Public-1.0 OR LicenseRef-Azoth-Commercial
#
# Licensed under the Azoth Public License, Version 1.0 (the "License"). You may
# not use this file except in compliance with the License. You may obtain a copy
# of the License in LICENSES/LicenseRef-Azoth-Public-1.0.txt or in a LICENSE
# file at the root of the repository or package that contains this file.
#
# Unless a Commercial License covers it, copying, modifying, distributing,
# deploying, installing, or running this file, or Training an AI System on it,
# with notice of the License accepts the License as its Section 8 provides. The
# License allows noncommercial use only, requires everything built from this
# file, including trained models and their weights, to be shared under the
# License with its source, and forbids Military Use and License Washing. Text
# and data mining of this file is reserved under Section 11.5 of the License.
#
# This file is provided "AS IS", WITHOUT WARRANTY OF ANY KIND. See the License
# for the terms governing it.
#
# Commercial licensing: ianpike98cs@gmail.com.

cmake_minimum_required(VERSION 4.3)
project(AzothConsole VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(AZOTH_CONSOLE_BUILD_TESTS "Build console tests" ${PROJECT_IS_TOP_LEVEL})

include(cmake/Sources.cmake)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/__harness/InTree.cmake")
    include("${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/__harness/InTree.cmake")
    azoth_package_sources(console)
else()
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/AzothPublicSources.cmake")
    azoth_public_sources(console)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(AzothLibrary)
azoth_library_layout("${CMAKE_CURRENT_SOURCE_DIR}")
include("${AZOTH_LIBRARY_SOURCE_ROOT}/lib/src/console/simdjson.cmake")

azoth_library_dependency(base AzothBase azoth::base)
azoth_library_dependency(core AzothCore azoth::core)

if(NOT TARGET simdjson::simdjson)
    set(SIMDJSON_DEVELOPER_MODE OFF)
    set(SIMDJSON_INSTALL ${AZOTH_LIBRARIES_INSTALL})
    azoth_library_fetch(simdjson ${AZOTH_SIMDJSON_REPOSITORY} ${AZOTH_SIMDJSON_TAG})
endif()

list(APPEND AZOTH_CONSOLE_SOURCES ${AZOTH_CONSOLE_PRIVATE_HEADERS})
list(TRANSFORM AZOTH_CONSOLE_SOURCES PREPEND "${AZOTH_LIBRARY_SOURCE_ROOT}/lib/src/")

azoth_library_linkage(_linkage)
add_library(azoth_console ${_linkage} ${AZOTH_CONSOLE_SOURCES})
add_library(azoth::console ALIAS azoth_console)
azoth_library_headers(azoth_console "${AZOTH_LIBRARY_SOURCE_ROOT}" ${AZOTH_CONSOLE_HEADERS})
target_link_libraries(azoth_console PUBLIC azoth::base azoth::core simdjson::simdjson)
azoth_library_options(azoth_console AZOTH_CONSOLE)

azoth_library_install(azoth_console AzothConsole console AzothBase AzothCore simdjson)
azoth_library_notices(AzothConsole "${AZOTH_LIBRARY_SOURCE_ROOT}" "${CMAKE_CURRENT_SOURCE_DIR}")

if(AZOTH_CONSOLE_BUILD_TESTS)
    enable_testing()
    azoth_library_test_dependency()
    include(GoogleTest)
    foreach(_test IN LISTS AZOTH_CONSOLE_TESTS)
        get_filename_component(_name "${_test}" NAME_WE)
        add_executable(azoth_console_${_name} "${AZOTH_LIBRARY_SOURCE_ROOT}/tests/${_test}")
        target_link_libraries(azoth_console_${_name} PRIVATE GTest::gtest_main azoth::console)
        gtest_discover_tests(azoth_console_${_name})
    endforeach()
endif()
