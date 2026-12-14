# ---------------------------------------------------------------------------
# zg-cli — command-line supervisor driver
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

# This directory is part of the root build; its dependencies (zg-simulator,
# zg-evidence, ...) are defined by the repository's top-level CMakeLists.txt.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    get_filename_component(_zg_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
    message(FATAL_ERROR
        "apps/zg-cli cannot be configured on its own.\n"
        "Configure the repository root instead, e.g.:\n"
        "  cmake -S \"${_zg_root}\" -B \"${_zg_root}/build/host-release\" -G Ninja "
        "-DCMAKE_BUILD_TYPE=Release -DZURIGENMEDASSIST_BUILD_TESTS=OFF\n"
        "In Momentics/Eclipse or VS Code, import or open the repository root "
        "(the folder containing CMakePresets.json), not apps/zg-cli.")
endif()

file(GLOB_RECURSE ZG_CLI_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

# Provide a stub main if no sources exist yet, so the target links cleanly.
if(NOT ZG_CLI_SOURCES)
    set(ZG_CLI_STUB "${CMAKE_CURRENT_BINARY_DIR}/zg_cli_stub.cpp")
    file(WRITE "${ZG_CLI_STUB}" "int main() { return 0; }\n")
    set(ZG_CLI_SOURCES "${ZG_CLI_STUB}")
endif()

add_executable(zg-cli ${ZG_CLI_SOURCES})

target_compile_features(zg-cli PRIVATE cxx_std_20)

target_link_libraries(zg-cli
    PRIVATE
        zg-simulator
        zg-evidence
        zg-transport
        zg-reporting
)

target_include_directories(zg-cli
    PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

if(ZURIGENMEDASSIST_BUILD_TESTS)
    # Several robots on one map: every scenario must end as expected for each robot.
    foreach(_zg_multi IN ITEMS two-robots-clear two-robots-person robot-estop head-on
                             site-stop estop-and-site-stop five-robots-three-stopped)
        add_test(NAME cli.run_multi.${_zg_multi}
                 COMMAND zg-cli run-multi ${_zg_multi})
        set_tests_properties(cli.run_multi.${_zg_multi} PROPERTIES
                 PASS_REGULAR_EXPRESSION "MULTI RESULT: PASS")
    endforeach()
    add_test(NAME cli.replay_roundtrip
             COMMAND "${CMAKE_COMMAND}" -DCLI=$<TARGET_FILE:zg-cli>
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/replay-roundtrip
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/replay_roundtrip.cmake")
endif()
