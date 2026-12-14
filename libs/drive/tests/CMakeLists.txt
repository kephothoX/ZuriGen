cmake_minimum_required(VERSION 3.25)

# GTest is provided via FetchContent in the root CMakeLists.txt.
file(GLOB_RECURSE ZG_DRIVE_TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
)

add_executable(zg-drive-tests ${ZG_DRIVE_TEST_SOURCES})
target_link_libraries(zg-drive-tests
    PRIVATE
        zg-drive-core
        zg-drive-gate
        GTest::gtest
        GTest::gtest_main
)
target_compile_features(zg-drive-tests PRIVATE cxx_std_20)

include(GoogleTest)
gtest_discover_tests(zg-drive-tests)