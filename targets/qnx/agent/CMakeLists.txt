# ---------------------------------------------------------------------------
# zg-agent — QNX 8.0 native supervisory service
# Only built when ZURIGENMEDASSIST_QNX_TARGET is ON.
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

if(NOT ZURIGENMEDASSIST_QNX_TARGET)
    message(STATUS "zg-agent: skipped (ZURIGENMEDASSIST_QNX_TARGET is OFF)")
    return()
endif()

file(GLOB_RECURSE ZG_AGENT_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

if(NOT ZG_AGENT_SOURCES)
    set(ZG_AGENT_STUB "${CMAKE_CURRENT_BINARY_DIR}/zg_agent_stub.cpp")
    file(WRITE "${ZG_AGENT_STUB}" "int main() { return 0; }\n")
    set(ZG_AGENT_SOURCES "${ZG_AGENT_STUB}")
endif()

add_executable(zg-agent ${ZG_AGENT_SOURCES})

target_compile_features(zg-agent PRIVATE cxx_std_20)

target_link_libraries(zg-agent
    PRIVATE
        zg-policy
        zg-transport
        zg-evidence
        slog2           # QNX system logger (sloginfo)
)

target_include_directories(zg-agent
    PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

# QNX-specific compile definitions.
# _QNX_SOURCE enables QNX extensions (e.g. pthread_mutex_timedlock,
# PTHREAD_MUTEX_RECURSIVE) which are gated behind that macro on QNX 8.
target_compile_definitions(zg-agent PRIVATE
    ZG_QNX_TARGET=1
    _QNX_SOURCE=1
)

# QNX-only code can't be checked by the Linux static analysers, so the compiler does it.
target_compile_options(zg-agent PRIVATE -Wall -Wextra)
