cmake_minimum_required(VERSION 3.25)

# GTest is provided via FetchContent in the root CMakeLists.txt.
# No find_package() call is needed here.

file(GLOB_RECURSE ZG_DOMAIN_TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
)

if(NOT ZG_DOMAIN_TEST_SOURCES)
    set(ZG_DOMAIN_TEST_STUB "${CMAKE_CURRENT_BINARY_DIR}/zg_domain_tests_stub.cpp")
    file(WRITE "${ZG_DOMAIN_TEST_STUB}"
        "#include <gtest/gtest.h>\n"
        "// Placeholder — add real test files to libs/domain/tests/\n"
    )
    set(ZG_DOMAIN_TEST_SOURCES "${ZG_DOMAIN_TEST_STUB}")
endif()

add_executable(zg-domain-tests ${ZG_DOMAIN_TEST_SOURCES})

target_link_libraries(zg-domain-tests
    PRIVATE
        zg-domain
        GTest::gtest
        GTest::gtest_main
)

target_compile_features(zg-domain-tests PRIVATE cxx_std_20)

include(GoogleTest)
gtest_discover_tests(zg-domain-tests)
