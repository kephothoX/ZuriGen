# ---------------------------------------------------------------------------
# zg-vision -- perception adapter (portable C++ only)
#
# Calibration + ObservationBuilder.  Detectors live outside this library.
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

add_library(zg-vision STATIC
    src/calibration.cpp
    src/observation_builder.cpp
)
target_include_directories(zg-vision PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_compile_features(zg-vision PUBLIC cxx_std_20)
target_link_libraries(zg-vision PUBLIC zg-domain zg-geometry)

# ---------------------------------------------------------------------------
# Architecture guard: "vision cannot directly command the simulator".
# The adapter may only depend on domain types.  If anyone links it to the
# simulator, policy or transport layers, the configure step fails.
# ---------------------------------------------------------------------------
get_target_property(_zg_vision_links zg-vision LINK_LIBRARIES)
foreach(_forbidden zg-simulator zg-policy zg-transport zg-evidence)
    if(_forbidden IN_LIST _zg_vision_links)
        message(FATAL_ERROR
            "zg-vision must not link ${_forbidden}: perception produces data "
            "(Observations) and must never be able to command the simulator.")
    endif()
endforeach()

if(ZURIGENMEDASSIST_BUILD_TESTS)
    add_subdirectory(tests)
endif()
