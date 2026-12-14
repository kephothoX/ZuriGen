# QNX 8.0 x86_64 Cross-Compile Toolchain
# Requires: QNX_HOST and QNX_TARGET environment variables set by the QNX SDP.
#
# x86_64 is the architecture that runs at near-native speed in QEMU with
# KVM, so it is the recommended target for the on-target test run.
#
# Usage (after sourcing/calling qnxsdp-env):
#   cmake -S . -B build/qnx-x86_64 -G "Unix Makefiles" \
#         -DCMAKE_TOOLCHAIN_FILE=targets/qnx/toolchain-qnx8-x86_64.cmake \
#         -DZURIGENMEDASSIST_QNX_TARGET=ON -DZURIGENMEDASSIST_BUILD_TESTS=OFF \
#         -DZURIGENMEDASSIST_BUILD_UI=OFF

set(CMAKE_SYSTEM_NAME QNX)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

if(NOT DEFINED ENV{QNX_HOST} OR NOT DEFINED ENV{QNX_TARGET})
    message(FATAL_ERROR
        "QNX_HOST / QNX_TARGET are not set. Run the QNX SDP environment script first:\n"
        "  Windows: call <sdp>\\qnxsdp-env.bat\n"
        "  Linux/macOS: source <sdp>/qnxsdp-env.sh")
endif()

set(QNX_HOST   "$ENV{QNX_HOST}")
set(QNX_TARGET "$ENV{QNX_TARGET}")

if(CMAKE_HOST_WIN32)
    set(_QNX_EXE_SUFFIX ".exe")
else()
    set(_QNX_EXE_SUFFIX "")
endif()

set(CMAKE_C_COMPILER   "${QNX_HOST}/usr/bin/qcc${_QNX_EXE_SUFFIX}" CACHE PATH "QNX C compiler")
set(CMAKE_CXX_COMPILER "${QNX_HOST}/usr/bin/q++${_QNX_EXE_SUFFIX}" CACHE PATH "QNX C++ compiler")

set(CMAKE_AR
    "${QNX_HOST}/usr/bin/x86_64-pc-nto-qnx8.0.0-ar${_QNX_EXE_SUFFIX}"
    CACHE PATH "QNX archiver")
set(CMAKE_RANLIB
    "${QNX_HOST}/usr/bin/x86_64-pc-nto-qnx8.0.0-ranlib${_QNX_EXE_SUFFIX}"
    CACHE PATH "QNX ranlib")

# Avoid CMake injecting archiver flags the QNX binutils do not accept.
set(CMAKE_CXX_ARCHIVE_CREATE "<CMAKE_AR> rcs <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_CXX_ARCHIVE_APPEND "<CMAKE_AR> rs  <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_CXX_ARCHIVE_FINISH "<CMAKE_RANLIB> <TARGET>")
set(CMAKE_C_ARCHIVE_CREATE   "<CMAKE_AR> rcs <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_C_ARCHIVE_APPEND   "<CMAKE_AR> rs  <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_C_ARCHIVE_FINISH   "<CMAKE_RANLIB> <TARGET>")

# qcc target aliases (listed by `qcc -V`).
set(CMAKE_C_COMPILER_TARGET   "gcc_ntox86_64")
set(CMAKE_CXX_COMPILER_TARGET "gcc_ntox86_64_gpp")

set(CMAKE_SYSROOT "${QNX_TARGET}")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
