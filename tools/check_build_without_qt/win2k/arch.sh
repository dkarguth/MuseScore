#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
#
# Shared settings for the Windows 2000 cross build. Source this with ARCH set:
#   ARCH=sse2    Pentium 4 / Athlon 64 and later (default)
#   ARCH=nosse2  any i686 (Pentium Pro, II, III, Athlon XP...): x87 maths
#
# Everything (zlib, wxWidgets, FreeType, HarfBuzz, the engine, the composer) is
# compiled with the same flags, so one ARCH value decides the whole build.

ARCH="${ARCH:-sse2}"
case "$ARCH" in
    sse2)   ARCH_FLAGS="-march=pentium4 -mtune=generic -mfpmath=sse" ;;
    nosse2) ARCH_FLAGS="-march=i686 -mtune=generic -mfpmath=387" ;;
    *) echo "ARCH must be sse2 or nosse2, not '$ARCH'" >&2; exit 2 ;;
esac

# Windows 2000 API level: using anything newer fails at compile time
WIN2K_DEFINES="-D_WIN32_WINNT=0x0500 -DWINVER=0x0500 -D_WIN32_IE=0x0500"

HOST=i686-w64-mingw32
# The posix thread model is needed for std::thread / std::mutex in GCC 9
CC=$HOST-gcc-posix
CXX=$HOST-g++-posix

MU_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
WIN2K_DIR="$MU_ROOT/tools/check_build_without_qt/win2k"
BUILD_ROOT="${BUILD_ROOT:-$MU_ROOT/builds/win2k-$ARCH}"
DEPS="$BUILD_ROOT/deps"
DOWNLOADS="${DOWNLOADS:-$MU_ROOT/builds/win2k-downloads}"
