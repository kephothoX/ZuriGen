cmake_minimum_required(VERSION 3.25)

# ---------------------------------------------------------------------------
# QNX builds started without the full SDP environment.
#
# qcc refuses to run unless QNX_HOST and QNX_TARGET are set, and it must be on
# PATH for toolchain files that name it without a path (Momentics' do).
# Momentics may start CMake with QNX_HOST set but without qcc on PATH, or
# with no SDP variables at all.  Use QNX_HOST/QNX_TARGET when they point at a
# real SDP; otherwise locate the SDP the same way the project scripts do
# (QNX_BASE, then the qnx800 or qnx800_2 folder in the home directory).  Then
# put its usr/bin on PATH for this configure run and run every compile and
# link step with the same QNX_HOST and QNX_TARGET.
# ---------------------------------------------------------------------------
if(CMAKE_TOOLCHAIN_FILE)
    if(CMAKE_HOST_WIN32)
        file(TO_CMAKE_PATH "$ENV{USERPROFILE}" _zg_home)
        set(_zg_host_subdir "host/win64/x86_64")
        set(_zg_sep ";")
    else()
        set(_zg_home "$ENV{HOME}")
        set(_zg_host_subdir "host/linux/x86_64")
        set(_zg_sep ":")
    endif()

    unset(_zg_qnx_host)
    unset(_zg_qnx_target)
    if(DEFINED ENV{QNX_HOST} AND DEFINED ENV{QNX_TARGET})
        file(TO_CMAKE_PATH "$ENV{QNX_HOST}" _zg_env_host)
        file(TO_CMAKE_PATH "$ENV{QNX_TARGET}" _zg_env_target)
        if(EXISTS "${_zg_env_host}/usr/bin" AND EXISTS "${_zg_env_target}")
            set(_zg_qnx_host   "${_zg_env_host}")
            set(_zg_qnx_target "${_zg_env_target}")
        endif()
    endif()
    if(NOT _zg_qnx_host)
        file(TO_CMAKE_PATH "$ENV{QNX_BASE}" _zg_base)
        foreach(_zg_sdp IN ITEMS "${_zg_base}" "${_zg_home}/qnx800" "${_zg_home}/qnx800_2")
            if(_zg_sdp AND EXISTS "${_zg_sdp}/${_zg_host_subdir}/usr/bin" AND EXISTS "${_zg_sdp}/target/qnx")
                set(_zg_qnx_host   "${_zg_sdp}/${_zg_host_subdir}")
                set(_zg_qnx_target "${_zg_sdp}/target/qnx")
                message(STATUS "QNX SDP environment was not set; using ${_zg_sdp}")
                break()
            endif()
        endforeach()
    endif()

    if(_zg_qnx_host)
        set(ENV{QNX_HOST}   "${_zg_qnx_host}")
        set(ENV{QNX_TARGET} "${_zg_qnx_target}")
        find_program(_zg_qcc_on_path NAMES qcc NO_CACHE NO_CMAKE_PATH NO_CMAKE_SYSTEM_PATH)
        if(NOT _zg_qcc_on_path)
            file(TO_NATIVE_PATH "${_zg_qnx_host}/usr/bin" _zg_qnx_bin)
            set(ENV{PATH} "${_zg_qnx_bin}${_zg_sep}$ENV{PATH}")
            message(STATUS "qcc was not on PATH; added ${_zg_qnx_bin}")
        endif()
        set(_zg_qnx_launcher "${CMAKE_COMMAND}" -E env
            "QNX_HOST=${_zg_qnx_host}" "QNX_TARGET=${_zg_qnx_target}" --)
        foreach(_lang C CXX)
            set(CMAKE_${_lang}_COMPILER_LAUNCHER ${_zg_qnx_launcher})
            set(CMAKE_${_lang}_LINKER_LAUNCHER   ${_zg_qnx_launcher})
        endforeach()
    endif()
endif()

# ---------------------------------------------------------------------------
# Find Ninja when the generator asks for it but it is not on PATH.
#
# IDEs such as QNX Momentics configure with "-G Ninja" but run CMake with a
# PATH that does not include a Ninja executable (the QNX SDP does not ship
# one), which fails with "unable to find a build program corresponding to
# Ninja".  Look in the usual MSYS2 locations before project() needs it.
# An explicit -DCMAKE_MAKE_PROGRAM=... always wins.
# ---------------------------------------------------------------------------
if(CMAKE_GENERATOR MATCHES "Ninja" AND NOT CMAKE_MAKE_PROGRAM)
    find_program(ZG_NINJA_PROGRAM NAMES ninja ninja-build)
    if(NOT ZG_NINJA_PROGRAM AND CMAKE_HOST_WIN32)
        find_program(ZG_NINJA_PROGRAM NAMES ninja
                     PATHS "C:/msys64/ucrt64/bin" "C:/msys64/mingw64/bin" "C:/msys64/usr/bin"
                     NO_DEFAULT_PATH)
    endif()
    if(ZG_NINJA_PROGRAM)
        set(CMAKE_MAKE_PROGRAM "${ZG_NINJA_PROGRAM}" CACHE FILEPATH "Ninja build tool" FORCE)
        message(STATUS "Using Ninja: ${ZG_NINJA_PROGRAM}")
    endif()
endif()

# ---------------------------------------------------------------------------
# Windows + MinGW (MSYS2): make the compiler load its OWN runtime DLLs.
#
# g++'s cc1plus/ld resolve libgmp, libzstd, libwinpthread, libstdc++ ... via
# PATH.  Other software on PATH (e.g. PostgreSQL\bin) ships older copies with
# the same names, and the compiler then fails silently ("compiler is broken").
# Must run before project(), which performs the compiler checks.
#   * configure time: prepend the compiler dir to this process's PATH
#     (inherited by the compiler checks and try_compile).
#   * build time: run compile/link steps through `cmake -E env` with the
#     same PATH prepended, so plain `cmake --build` works from any shell.
# ---------------------------------------------------------------------------
if(CMAKE_HOST_WIN32 AND NOT CMAKE_TOOLCHAIN_FILE)
    set(_zg_mingw_bin "")
    if(CMAKE_CXX_COMPILER)
        get_filename_component(_zg_cxx_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
        if(EXISTS "${_zg_cxx_dir}/libstdc++-6.dll")
            set(_zg_mingw_bin "${_zg_cxx_dir}")
        endif()
    elseif(EXISTS "C:/msys64/ucrt64/bin/g++.exe")
        set(_zg_mingw_bin "C:/msys64/ucrt64/bin")
        set(CMAKE_CXX_COMPILER "C:/msys64/ucrt64/bin/g++.exe")
        set(CMAKE_C_COMPILER   "C:/msys64/ucrt64/bin/gcc.exe")
    endif()
    if(_zg_mingw_bin)
        file(TO_NATIVE_PATH "${_zg_mingw_bin}" _zg_mingw_bin_native)
        set(ENV{PATH} "${_zg_mingw_bin_native};$ENV{PATH}")
        set(_zg_env_launcher
            "${CMAKE_COMMAND}" -E env --modify "PATH=path_list_prepend:${_zg_mingw_bin_native}" --)
        foreach(_lang C CXX)
            set(CMAKE_${_lang}_COMPILER_LAUNCHER ${_zg_env_launcher})
            set(CMAKE_${_lang}_LINKER_LAUNCHER   ${_zg_env_launcher})
        endforeach()
    endif()
endif()

project(ZuriGen VERSION 1.0.0 LANGUAGES CXX)

# ---------------------------------------------------------------------------
# Language standard
# ---------------------------------------------------------------------------
option(ZURIGENMEDASSIST_CXX17 "Fall back to C++17 instead of C++20" OFF)

if(ZURIGENMEDASSIST_CXX17)
    set(CMAKE_CXX_STANDARD 17)
else()
    set(CMAKE_CXX_STANDARD 20)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# MinGW (MSYS2) host: link the GCC runtime statically.  Otherwise every .exe
# loads libstdc++-6.dll / libgcc_s_seh-1.dll / libwinpthread-1.dll from the
# first PATH folder that has them; other software (e.g. PostgreSQL\bin) ships
# older copies, which fails with "Entry Point Not Found".
# ---------------------------------------------------------------------------
if(MINGW)
    add_link_options(-static)
endif()

# ---------------------------------------------------------------------------
# Build options
# ---------------------------------------------------------------------------
# Defaults follow the toolchain, so IDEs that supply their own QNX toolchain
# (e.g. Momentics with a QNX launch target) get zg-agent/zg-selftest without
# extra flags.  Explicit -D values still win.
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    set(_zg_on_qnx ON)
    set(_zg_on_host OFF)
else()
    set(_zg_on_qnx OFF)
    set(_zg_on_host ON)
endif()

option(ZURIGENMEDASSIST_BUILD_TESTS   "Build GoogleTest unit/integration tests" ${_zg_on_host})
option(ZURIGENMEDASSIST_BUILD_UI      "Build the zg-dashboard web-UI application" ${_zg_on_host})
option(ZURIGENMEDASSIST_QNX_TARGET    "Build QNX-only targets (requires QNX SDP)"  ${_zg_on_qnx})

if(ZURIGENMEDASSIST_QNX_TARGET AND NOT CMAKE_SYSTEM_NAME STREQUAL "QNX")
    message(FATAL_ERROR
        "ZURIGENMEDASSIST_QNX_TARGET=ON requires a QNX toolchain "
        "(e.g. -DCMAKE_TOOLCHAIN_FILE=targets/qnx/toolchain-qnx8-x86_64.cmake).")
endif()

# ---------------------------------------------------------------------------
# Testing infrastructure — fetch GoogleTest v1.14.0
# ---------------------------------------------------------------------------
if(ZURIGENMEDASSIST_BUILD_TESTS)
    include(CTest)
    enable_testing()

    include(FetchContent)
    FetchContent_Declare(
        googletest
        URL      https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
        URL_HASH SHA256=1f357c27ca988c3f7c6b4bf68a9395005ac6761f034046e9dde0896e3aba00e4
    )
    # Prevent GTest from overriding our compiler/linker settings on Windows
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()

# ---------------------------------------------------------------------------
# Library subdirectories
# ---------------------------------------------------------------------------
add_subdirectory(libs/domain)
add_subdirectory(libs/geometry)
add_subdirectory(libs/policy)
add_subdirectory(libs/simulator)
add_subdirectory(libs/evidence)
add_subdirectory(libs/transport)
add_subdirectory(libs/drive)
add_subdirectory(libs/reporting)
add_subdirectory(libs/vision)

# ---------------------------------------------------------------------------
# Application subdirectories
# ---------------------------------------------------------------------------
add_subdirectory(apps/zg-cli)


if(ZURIGENMEDASSIST_BUILD_UI)
    add_subdirectory(apps/zg-dashboard)
endif()

option(ZURIGENMEDASSIST_BUILD_CODELABS "Build the codelab programs" ON)
if(ZURIGENMEDASSIST_BUILD_CODELABS)
    add_subdirectory(codelabs)
endif()

# Host-only scratch space for your own experiments (see QUICK_START.md).
if(NOT ZURIGENMEDASSIST_QNX_TARGET)
    add_subdirectory(prototypes)
endif()

# ---------------------------------------------------------------------------
# QNX-only targets
# ---------------------------------------------------------------------------
if(ZURIGENMEDASSIST_QNX_TARGET)
    add_subdirectory(targets/qnx/agent)
    add_subdirectory(targets/qnx/client)
    add_subdirectory(targets/qnx/drive)
endif()
