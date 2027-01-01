# SPDX-License-Identifier: MIT
# TimeSeriesProviderComponent: a HydroCouple component that reads time series
# from files and hands them to other components on a clock.
#
# It builds as one loadable plug-in publishing itself through the SDK's
# componentabi.h convention, so HydroCoupleComposer, the headless runner and
# the Python loader pick it up like any other component.

cmake_minimum_required(VERSION 3.24)

project(TimeSeriesProviderComponent VERSION 0.1.0 LANGUAGES CXX)
# Follows the number wherever the version shows. Empty for a full release.
set(TIMESERIESPROVIDER_VERSION_SUFFIX "-beta.1")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)

option(TIMESERIESPROVIDER_BUILD_TESTS "Build the test suite" ON)

# ── HydroCoupleSDK (required, built with NetCDF) ────────────────────────────
#
# One release of it, the one requirements.txt names: the component and its host
# share the SDK's classes, so they must come from the same release. The source
# stops the build when it finds another.
set(TIMESERIESPROVIDER_SDK_VERSION "2.0.0-beta.2" CACHE STRING
    "HydroCoupleSDK release to build against")

# Preferred: an installed SDK found via CMAKE_PREFIX_PATH.
# Fallback:  point TIMESERIESPROVIDER_SDK_SOURCE_DIR at a source checkout to
#            build it in-tree.
set(TIMESERIESPROVIDER_SDK_SOURCE_DIR "" CACHE PATH
    "HydroCoupleSDK source checkout to build in-tree when no installed package is found")

find_package(HydroCoupleSDK 2.0 CONFIG)

if(NOT HydroCoupleSDK_FOUND)
    if(TIMESERIESPROVIDER_SDK_SOURCE_DIR AND
       EXISTS "${TIMESERIESPROVIDER_SDK_SOURCE_DIR}/CMakeLists.txt")
        message(STATUS "TimeSeriesProviderComponent: building HydroCoupleSDK in-tree from ${TIMESERIESPROVIDER_SDK_SOURCE_DIR}")
        add_subdirectory("${TIMESERIESPROVIDER_SDK_SOURCE_DIR}"
                         "${CMAKE_BINARY_DIR}/_hydrocouplesdk")
    else()
        message(FATAL_ERROR
            "HydroCoupleSDK 2.0 was not found.\n"
            "  Either run  pip install -r requirements.txt  and pass\n"
            "  -DCMAKE_PREFIX_PATH=\"$(python -m hydrocouplesdk --prefix)\",\n"
            "  or pass -DTIMESERIESPROVIDER_SDK_SOURCE_DIR=<path-to-HydroCoupleSDK> to build it in-tree.")
    endif()
endif()

if(NOT TARGET HydroCoupleSDK::HydroCoupleSDK AND TARGET HydroCoupleSDK)
    add_library(HydroCoupleSDK::HydroCoupleSDK ALIAS HydroCoupleSDK)
endif()

# Hidden visibility: the ABI header marks the two entry points
# default-visibility itself, so nothing else needs to leak.
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

# The NetCDF functions come out of the SDK library, which carries the one copy
# a process may have (hydrocouplesdk/io/iolibrarylock.h). Only the header is
# needed here: that of the NetCDF release in the pinned SDK.
set(TIMESERIESPROVIDER_NETCDF_INCLUDE "${PROJECT_BINARY_DIR}/netcdf-c-4.9.3")
file(DOWNLOAD
    https://raw.githubusercontent.com/Unidata/netcdf-c/v4.9.3/include/netcdf.h
    "${TIMESERIESPROVIDER_NETCDF_INCLUDE}/netcdf.h"
    EXPECTED_HASH SHA256=1acc9c36d47934eda6e2288000326103fbb9d8420183078c6a66ce6b4bd87454)

add_library(timeseriesprovider_component MODULE src/timeseriesprovidercomponent.cpp)
target_link_libraries(timeseriesprovider_component
    PRIVATE HydroCoupleSDK::HydroCoupleSDK)
target_include_directories(timeseriesprovider_component
    PRIVATE "${TIMESERIESPROVIDER_NETCDF_INCLUDE}")
target_compile_definitions(timeseriesprovider_component PRIVATE
    TIMESERIESPROVIDER_VERSION="${PROJECT_VERSION}${TIMESERIESPROVIDER_VERSION_SUFFIX}"
    TIMESERIESPROVIDER_SDK_VERSION="${TIMESERIESPROVIDER_SDK_VERSION}")
set_target_properties(timeseriesprovider_component PROPERTIES
    # A release file holds the SDK library beside the plug-in.
    INSTALL_RPATH "$<IF:$<PLATFORM_ID:Darwin>,@loader_path,$ORIGIN>"
    OUTPUT_NAME timeseriesprovider-component
    LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/components")
install(TARGETS timeseriesprovider_component
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/hydrocouple/components)

if(TIMESERIESPROVIDER_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
