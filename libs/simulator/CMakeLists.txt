# ---------------------------------------------------------------------------
# zg-simulator — deterministic hospital-robot simulator
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

file(GLOB_RECURSE ZG_SIMULATOR_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h"
)
file(GLOB_RECURSE ZG_SIMULATOR_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

add_library(zg-simulator STATIC ${ZG_SIMULATOR_SOURCES} ${ZG_SIMULATOR_HEADERS})

if(NOT ZG_SIMULATOR_SOURCES)
    set_target_properties(zg-simulator PROPERTIES LINKER_LANGUAGE CXX)
endif()

target_include_directories(zg-simulator
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(zg-simulator PUBLIC cxx_std_20)

target_link_libraries(zg-simulator
    PUBLIC
        zg-policy
        zg-domain
        zg-geometry
)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(ZURIGENMEDASSIST_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
    add_subdirectory(tests)
endif()
