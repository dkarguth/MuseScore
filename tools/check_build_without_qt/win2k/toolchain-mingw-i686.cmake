# SPDX-License-Identifier: GPL-3.0-only
#
# CMake toolchain for the Windows 2000 build (32-bit MinGW-w64, posix threads).
# Set WIN2K_ARCH_FLAGS and WIN2K_DEPS (build.sh does this from arch.sh).

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 5.0) # Windows 2000
set(CMAKE_SYSTEM_PROCESSOR i686)

set(CMAKE_C_COMPILER i686-w64-mingw32-gcc-posix)
set(CMAKE_CXX_COMPILER i686-w64-mingw32-g++-posix)
set(CMAKE_RC_COMPILER i686-w64-mingw32-windres)

set(WIN2K_ARCH_FLAGS "-march=pentium4 -mtune=generic -mfpmath=sse" CACHE STRING "CPU flags (see win2k/arch.sh)")
set(WIN2K_DEPS "" CACHE PATH "Prefix of the cross-built zlib and wxWidgets")

set(_win2k_flags "${WIN2K_ARCH_FLAGS} -D_WIN32_WINNT=0x0500 -DWINVER=0x0500 -D_WIN32_IE=0x0500")
set(CMAKE_C_FLAGS_INIT "${_win2k_flags}")
set(CMAKE_CXX_FLAGS_INIT "${_win2k_flags}")
# Static runtime: no libgcc/libstdc++/libwinpthread DLLs to ship
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static -static-libgcc -static-libstdc++")

set(CMAKE_FIND_ROOT_PATH /usr/i686-w64-mingw32 ${WIN2K_DEPS})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
