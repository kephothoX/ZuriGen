# ---------------------------------------------------------------------------
# zg-drive -- drives the ZuriGen hospital simulation by exchanging every step
# with the running zg-agent over QNX message passing.
# Only built when ZURIGENMEDASSIST_QNX_TARGET is ON.  SIMULATION ONLY.
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

if(NOT ZURIGENMEDASSIST_QNX_TARGET)
    return()
endif()

add_executable(zg-drive src/main.cpp src/agent_exchange.cpp)
target_compile_features(zg-drive PRIVATE cxx_std_20)
target_link_libraries(zg-drive PRIVATE zg-drive-core zg-drive-gate zg-transport)
target_compile_definitions(zg-drive PRIVATE ZG_QNX_TARGET=1 _QNX_SOURCE=1)
target_compile_options(zg-drive PRIVATE -Wall -Wextra)
