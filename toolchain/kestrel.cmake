# SPDX-License-Identifier: BSD-2-Clause
# CMake toolchain file for building software for Kestrel:
#   cmake -DCMAKE_TOOLCHAIN_FILE=toolchain/kestrel.cmake ...
set(CMAKE_SYSTEM_NAME Kestrel)
set(CMAKE_SYSTEM_PROCESSOR i686)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")

set(CMAKE_C_COMPILER "${CMAKE_CURRENT_LIST_DIR}/kestrel-cc")
set(CMAKE_CXX_COMPILER "${CMAKE_CURRENT_LIST_DIR}/kestrel-c++")
set(CMAKE_AR "${CMAKE_CURRENT_LIST_DIR}/kestrel-ar" CACHE FILEPATH "")
set(CMAKE_RANLIB "${CMAKE_CURRENT_LIST_DIR}/kestrel-ranlib" CACHE FILEPATH "")

set(CMAKE_SYSROOT "${CMAKE_CURRENT_LIST_DIR}/../build/sysroot")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Configure checks link real executables, so that a function
# check finds only what libc really has; they cannot be run on the host.
set(CMAKE_CROSSCOMPILING_EMULATOR "")
