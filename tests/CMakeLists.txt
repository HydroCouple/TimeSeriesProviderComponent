# SPDX-License-Identifier: MIT
include(FetchContent)
FetchContent_Declare(googletest
    URL https://github.com/google/googletest/releases/download/v1.15.2/googletest-1.15.2.tar.gz
    URL_HASH SHA256=7b42b4d6ed48810c5362c265a17faebe90dc2373c885e5216439d37927f02926)
set(INSTALL_GTEST OFF)
FetchContent_MakeAvailable(googletest)

add_executable(TimeSeriesProviderComponentTests test_timeseriesprovider.cpp)

target_link_libraries(TimeSeriesProviderComponentTests
    PRIVATE
        HydroCoupleSDK::HydroCoupleSDK
        GTest::gtest
        GTest::gtest_main
        ${CMAKE_DL_LIBS}
)

# The plug-in is loaded with dlopen, as a host loads it. Every file a test
# writes goes under tests/output, where it can be read after the run.
target_compile_definitions(TimeSeriesProviderComponentTests PRIVATE
    TIMESERIESPROVIDER_PLUGIN="$<TARGET_FILE:timeseriesprovider_component>"
    TIMESERIESPROVIDER_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    TIMESERIESPROVIDER_OUTPUT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/output")

add_dependencies(TimeSeriesProviderComponentTests timeseriesprovider_component)

include(GoogleTest)
gtest_discover_tests(TimeSeriesProviderComponentTests)
