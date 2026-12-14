# QNX 8.0 AArch64 Cross-Compile Toolchain
# Requires: QNX_HOST and QNX_TARGET environment variables set by the QNX SDP.
#
# Usage:
#   cmake --preset qnx-release
#   (or: cmake -DCMAKE_TOOLCHAIN_FILE=targets/qnx/toolchain-qnx8-aarch64.cmake ...)

set(CMAKE_SYSTEM_NAME QNX)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

# QNX SDP root — must be set in the shell environment before invoking CMake.
if(NOT DEFINED ENV{QNX_HOST})
    message(FATAL_ERROR
        "QNX_HOST environment variable is not set.\n"
        "Source the QNX SDP environment script before configuring:\n"
        "  source $QNX_SDP_ROOT/qnxsdp-env.sh"
    )
endif()

set(QNX_HOST    "$ENV{QNX_HOST}")
set(QNX_TARGET  "$ENV{QNX_TARGET}")

# On Windows the QNX SDP ships .exe wrappers; append the suffix explicitly.
if(CMAKE_HOST_WIN32)
    set(_QNX_EXE_SUFFIX ".exe")
else()
    set(_QNX_EXE_SUFFIX "")
endif()

set(CMAKE_C_COMPILER   "${QNX_HOST}/usr/bin/qcc${_QNX_EXE_SUFFIX}"  CACHE PATH "QNX C compiler")
set(CMAKE_CXX_COMPILER "${QNX_HOST}/usr/bin/q++${_QNX_EXE_SUFFIX}"  CACHE PATH "QNX C++ compiler")

# Explicit archiver and ranlib (required when make can't find them via PATH)
set(CMAKE_AR
    "${QNX_HOST}/usr/bin/aarch64-unknown-nto-qnx8.0.0-ar${_QNX_EXE_SUFFIX}"
    CACHE PATH "QNX archiver")
set(CMAKE_RANLIB
    "${QNX_HOST}/usr/bin/aarch64-unknown-nto-qnx8.0.0-ranlib${_QNX_EXE_SUFFIX}"
    CACHE PATH "QNX ranlib")

# Override archive commands to avoid CMake injecting unsupported -z flag
set(CMAKE_CXX_ARCHIVE_CREATE "<CMAKE_AR> rcs <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_CXX_ARCHIVE_APPEND "<CMAKE_AR> rs  <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_CXX_ARCHIVE_FINISH "<CMAKE_RANLIB> <TARGET>")
set(CMAKE_C_ARCHIVE_CREATE   "<CMAKE_AR> rcs <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_C_ARCHIVE_APPEND   "<CMAKE_AR> rs  <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_C_ARCHIVE_FINISH   "<CMAKE_RANLIB> <TARGET>")

# QCC uses a short target alias, NOT the full GNU triple.
# Valid aliases listed in $QNX_HOST/etc/qcc (see qcc --version):
#   gcc_ntoaarch64le / gcc_ntoaarch64le_gpp  — AArch64 LE (little-endian)
set(CMAKE_C_COMPILER_TARGET   "gcc_ntoaarch64le")
set(CMAKE_CXX_COMPILER_TARGET "gcc_ntoaarch64le_gpp")

set(CMAKE_SYSROOT "${QNX_TARGET}")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
