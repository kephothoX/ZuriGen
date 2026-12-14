# ---------------------------------------------------------------------------
# zg-geometry -- spatial primitives, map zones, pose math
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

file(GLOB_RECURSE ZG_GEOMETRY_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h"
)
file(GLOB_RECURSE ZG_GEOMETRY_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

add_library(zg-geometry STATIC ${ZG_GEOMETRY_SOURCES} ${ZG_GEOMETRY_HEADERS})

if(NOT ZG_GEOMETRY_SOURCES)
    set_target_properties(zg-geometry PROPERTIES LINKER_LANGUAGE CXX)
endif()

target_include_directories(zg-geometry
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(zg-geometry PUBLIC cxx_std_20)

target_link_libraries(zg-geometry
    PUBLIC zg-domain
)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(ZURIGENMEDASSIST_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
    add_subdirectory(tests)
endif()
