# ---------------------------------------------------------------------------
# prototypes/ -- your own experiments.  Each .cpp file in this folder becomes
# an executable of the same name, linked against the simulator and policy.
# Add a file, re-run CMake, and it appears as a build target.
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

file(GLOB _prototype_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
foreach(_source ${_prototype_sources})
    get_filename_component(_name "${_source}" NAME_WE)
    add_executable(${_name} "${_source}")
    target_link_libraries(${_name} PRIVATE zg-simulator zg-vision zg-evidence)
    target_compile_features(${_name} PRIVATE cxx_std_20)
endforeach()
