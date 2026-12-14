cmake_minimum_required(VERSION 3.25)

add_executable(zg-evidence-tests
    test_sha256.cpp
    test_chain.cpp
    test_replay.cpp
)

target_link_libraries(zg-evidence-tests
    PRIVATE
        zg-evidence
        GTest::gtest_main
)

target_compile_features(zg-evidence-tests PRIVATE cxx_std_20)

include(GoogleTest)
gtest_discover_tests(zg-evidence-tests)
