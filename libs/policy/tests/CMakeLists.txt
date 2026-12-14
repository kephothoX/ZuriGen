cmake_minimum_required(VERSION 3.25)

file(GLOB_RECURSE ZG_POLICY_TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
)

add_executable(zg-policy-tests ${ZG_POLICY_TEST_SOURCES})

target_link_libraries(zg-policy-tests
    PRIVATE
        zg-policy
        zg-domain
        zg-geometry
        GTest::gtest
        GTest::gtest_main
)

target_compile_features(zg-policy-tests PRIVATE cxx_std_20)

include(GoogleTest)
gtest_discover_tests(zg-policy-tests)
