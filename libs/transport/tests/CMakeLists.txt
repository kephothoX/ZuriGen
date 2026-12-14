cmake_minimum_required(VERSION 3.25)

add_executable(zg-transport-tests
    test_message.cpp
    test_loopback.cpp
    test_operator_auth.cpp
    test_robot_supervisor.cpp
)

target_link_libraries(zg-transport-tests
    PRIVATE
        zg-transport
        GTest::gtest_main
)

target_compile_features(zg-transport-tests PRIVATE cxx_std_20)

include(GoogleTest)
gtest_discover_tests(zg-transport-tests)
