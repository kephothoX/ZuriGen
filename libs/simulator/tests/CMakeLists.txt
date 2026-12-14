cmake_minimum_required(VERSION 3.25)

# GTest is provided via FetchContent in the root CMakeLists.txt.

file(GLOB_RECURSE ZG_SIMULATOR_TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
)

if(NOT ZG_SIMULATOR_TEST_SOURCES)
    set(ZG_SIMULATOR_TEST_STUB "${CMAKE_CURRENT_BINARY_DIR}/zg_simulator_tests_stub.cpp")
    file(WRITE "${ZG_SIMULATOR_TEST_STUB}"
        "#include <gtest/gtest.h>\n"
        "// Placeholder — add real test files to libs/simulator/tests/\n"
    )
    set(ZG_SIMULATOR_TEST_SOURCES "${ZG_SIMULATOR_TEST_STUB}")
endif()

add_executable(zg-simulator-tests ${ZG_SIMULATOR_TEST_SOURCES})

target_link_libraries(zg-simulator-tests
    PRIVATE
        zg-simulator
        zg-domain
        zg-geometry
        GTest::gtest
        GTest::gtest_main
)

target_compile_features(zg-simulator-tests PRIVATE cxx_std_20)

include(GoogleTest)
gtest_discover_tests(zg-simulator-tests)
