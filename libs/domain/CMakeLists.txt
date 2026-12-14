# ---------------------------------------------------------------------------
# zg-domain -- core domain types (RobotState, Zone, ObstacleSet, Decision ...)
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

file(GLOB_RECURSE ZG_DOMAIN_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h"
)
file(GLOB_RECURSE ZG_DOMAIN_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

add_library(zg-domain STATIC ${ZG_DOMAIN_SOURCES} ${ZG_DOMAIN_HEADERS})

if(NOT ZG_DOMAIN_SOURCES)
    set_target_properties(zg-domain PROPERTIES LINKER_LANGUAGE CXX)
endif()

target_include_directories(zg-domain
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(zg-domain PUBLIC cxx_std_20)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(ZURIGENMEDASSIST_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
    add_subdirectory(tests)
endif()
