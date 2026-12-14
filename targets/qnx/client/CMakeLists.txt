# ---------------------------------------------------------------------------
# zg-selftest — on-target acceptance test + latency benchmark for zg-agent
# Only built when ZURIGENMEDASSIST_QNX_TARGET is ON.
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

if(NOT ZURIGENMEDASSIST_QNX_TARGET)
    return()
endif()

add_executable(zg-selftest src/main.cpp)
target_compile_features(zg-selftest PRIVATE cxx_std_20)
target_link_libraries(zg-selftest PRIVATE zg-transport)
target_compile_definitions(zg-selftest PRIVATE ZG_QNX_TARGET=1 _QNX_SOURCE=1)
target_compile_options(zg-selftest PRIVATE -Wall -Wextra)
