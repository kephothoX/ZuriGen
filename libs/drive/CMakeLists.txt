# ---------------------------------------------------------------------------
# zg-drive libraries -- the portable half of zg-drive (the program that drives
# the ZuriGen simulation by exchanging every step with the running zg-agent).
#
#   zg-drive-core  presets, reply parsing, the drive session, the text map,
#                  the drive loop and an in-process agent for tests.
#   zg-drive-gate  permit_gate.cpp alone.  Codelab 13 replaces this one file
#                  with the learner's version, so it is a separate target.
#
# No QNX headers here.  The MsgSend() call lives in targets/qnx/drive.
# SIMULATION ONLY.
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

add_library(zg-drive-core STATIC
    src/drive_presets.cpp
    src/agent_reply.cpp
    src/drive_session.cpp
    src/render.cpp
    src/multi_drive.cpp
    src/drive_loop.cpp
    src/local_agent.cpp
)
target_include_directories(zg-drive-core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)
target_compile_features(zg-drive-core PUBLIC cxx_std_20)
target_link_libraries(zg-drive-core
    PUBLIC
        zg-simulator
        zg-transport
        zg-policy
        zg-domain
)

add_library(zg-drive-gate STATIC src/permit_gate.cpp)
target_compile_features(zg-drive-gate PUBLIC cxx_std_20)
target_link_libraries(zg-drive-gate PUBLIC zg-drive-core)

if(NOT MSVC)
    target_compile_options(zg-drive-core PRIVATE -Wall -Wextra)
    target_compile_options(zg-drive-gate PRIVATE -Wall -Wextra)
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(ZURIGENMEDASSIST_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
    add_subdirectory(tests)
endif()