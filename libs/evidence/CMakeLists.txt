# ---------------------------------------------------------------------------
# zg-evidence — evidence ledger, decision records, replay snapshots
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

file(GLOB_RECURSE ZG_EVIDENCE_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h"
)
file(GLOB_RECURSE ZG_EVIDENCE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

add_library(zg-evidence STATIC ${ZG_EVIDENCE_SOURCES} ${ZG_EVIDENCE_HEADERS})

if(NOT ZG_EVIDENCE_SOURCES)
    set_target_properties(zg-evidence PROPERTIES LINKER_LANGUAGE CXX)
endif()

target_include_directories(zg-evidence
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(zg-evidence PUBLIC cxx_std_20)

target_link_libraries(zg-evidence
    PUBLIC zg-domain
)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(ZURIGENMEDASSIST_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
    add_subdirectory(tests)
endif()
