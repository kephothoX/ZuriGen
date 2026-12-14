# ---------------------------------------------------------------------------
# zg-policy — safety policy rules, permission evaluation, decision engine
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

file(GLOB_RECURSE ZG_POLICY_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h"
)
file(GLOB_RECURSE ZG_POLICY_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

add_library(zg-policy STATIC ${ZG_POLICY_SOURCES} ${ZG_POLICY_HEADERS})

if(NOT ZG_POLICY_SOURCES)
    set_target_properties(zg-policy PROPERTIES LINKER_LANGUAGE CXX)
endif()

target_include_directories(zg-policy
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(zg-policy PUBLIC cxx_std_20)

target_link_libraries(zg-policy
    PUBLIC
        zg-domain
        zg-geometry
)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(ZURIGENMEDASSIST_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
    add_subdirectory(tests)
endif()
