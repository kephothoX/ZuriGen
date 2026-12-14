# ---------------------------------------------------------------------------
# zg-reporting — report generation: HTML, JSON, text summaries
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

file(GLOB_RECURSE ZG_REPORTING_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h"
)
file(GLOB_RECURSE ZG_REPORTING_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

add_library(zg-reporting STATIC ${ZG_REPORTING_SOURCES} ${ZG_REPORTING_HEADERS})

if(NOT ZG_REPORTING_SOURCES)
    set_target_properties(zg-reporting PROPERTIES LINKER_LANGUAGE CXX)
endif()

target_include_directories(zg-reporting
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(zg-reporting PUBLIC cxx_std_20)

target_link_libraries(zg-reporting
    PUBLIC zg-evidence
)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(ZURIGENMEDASSIST_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
    add_subdirectory(tests)
endif()
