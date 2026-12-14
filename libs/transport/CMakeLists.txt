# ---------------------------------------------------------------------------
# zg-transport — IPC / message-passing layer (host: sockets; QNX: native IPC)
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

file(GLOB_RECURSE ZG_TRANSPORT_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h"
)
file(GLOB_RECURSE ZG_TRANSPORT_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

add_library(zg-transport STATIC ${ZG_TRANSPORT_SOURCES} ${ZG_TRANSPORT_HEADERS})

if(NOT ZG_TRANSPORT_SOURCES)
    set_target_properties(zg-transport PROPERTIES LINKER_LANGUAGE CXX)
endif()

target_include_directories(zg-transport
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(zg-transport PUBLIC cxx_std_20)

# zg-policy is needed only by context_builder.hpp (adapter -> inner layer).
target_link_libraries(zg-transport
    PUBLIC zg-domain zg-policy
)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(ZURIGENMEDASSIST_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
    add_subdirectory(tests)
endif()
