cmake_minimum_required(VERSION 3.25)
include(GoogleTest)

# Portable vision tests: always built.
add_executable(zg-vision-tests
    test_calibration.cpp
    test_observation_builder.cpp
    test_vision_cannot_command.cpp
)
# The integration test links the simulator; the vision LIBRARY itself never does.
target_link_libraries(zg-vision-tests PRIVATE zg-vision zg-simulator GTest::gtest_main)
target_compile_definitions(zg-vision-tests PRIVATE ZG_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
gtest_discover_tests(zg-vision-tests)
