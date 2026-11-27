#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
#
# Cross-builds the third-party libraries for the Windows 2000 build:
# zlib and wxWidgets 2.8 (native Windows port, static, Unicode).
# FreeType and HarfBuzz come with MuseScore and are built by CMake.
#
#   ARCH=sse2|nosse2 tools/check_build_without_qt/win2k/make-deps.sh

set -e
. "$(dirname "$0")/arch.sh"

ZLIB_VER=1.3.1
WX_VER=2.8.12
JOBS=$(nproc)

mkdir -p "$DOWNLOADS" "$DEPS" "$BUILD_ROOT/src"

fetch() { # url file
    [ -f "$DOWNLOADS/$2" ] || curl -sSL -o "$DOWNLOADS/$2" "$1"
}

# --- zlib ---------------------------------------------------------------------
if [ ! -f "$DEPS/lib/libz.a" ]; then
    echo "== zlib $ZLIB_VER ($ARCH)"
    fetch "https://github.com/madler/zlib/releases/download/v$ZLIB_VER/zlib-$ZLIB_VER.tar.gz" "zlib-$ZLIB_VER.tar.gz"
    rm -rf "$BUILD_ROOT/src/zlib-$ZLIB_VER"
    tar xzf "$DOWNLOADS/zlib-$ZLIB_VER.tar.gz" -C "$BUILD_ROOT/src"
    make -C "$BUILD_ROOT/src/zlib-$ZLIB_VER" -f win32/Makefile.gcc -j"$JOBS" libz.a \
        PREFIX=$HOST- CC="$CC" CFLAGS="-O2 $ARCH_FLAGS $WIN2K_DEFINES" > "$BUILD_ROOT/zlib.log" 2>&1
    mkdir -p "$DEPS/lib" "$DEPS/include"
    cp "$BUILD_ROOT/src/zlib-$ZLIB_VER/libz.a" "$DEPS/lib/"
    cp "$BUILD_ROOT/src/zlib-$ZLIB_VER/zlib.h" "$BUILD_ROOT/src/zlib-$ZLIB_VER/zconf.h" "$DEPS/include/"
fi

# --- wxWidgets 2.8 for Windows ------------------------------------------------
if [ ! -x "$DEPS/bin/wx-config" ]; then
    echo "== wxWidgets $WX_VER ($ARCH)"
    fetch "https://github.com/wxWidgets/wxWidgets/releases/download/v$WX_VER/wxWidgets-$WX_VER.tar.gz" "wxWidgets-$WX_VER.tar.gz"
    rm -rf "$BUILD_ROOT/src/wxWidgets-$WX_VER"
    tar xzf "$DOWNLOADS/wxWidgets-$WX_VER.tar.gz" -C "$BUILD_ROOT/src"
    mkdir -p "$BUILD_ROOT/src/wxWidgets-$WX_VER/build-msw"
    cd "$BUILD_ROOT/src/wxWidgets-$WX_VER/build-msw"
    # wx 2.8 predates C++11: build the library itself as C++98
    ../configure --host=$HOST --build="$(uname -m)-linux-gnu" --prefix="$DEPS" \
        --with-msw --enable-unicode --disable-shared --disable-debug \
        --without-libtiff --disable-mediactrl \
        --with-libpng=builtin --with-libjpeg=builtin --with-zlib=builtin --with-expat=builtin --with-regex=builtin \
        CC="$CC" CXX="$CXX" CPPFLAGS="$WIN2K_DEFINES" \
        CFLAGS="-O2 $ARCH_FLAGS" CXXFLAGS="-O2 $ARCH_FLAGS -std=gnu++98 -fpermissive -Wno-narrowing" \
        > "$BUILD_ROOT/wx-configure.log" 2>&1
    make -j"$JOBS" > "$BUILD_ROOT/wx-build.log" 2>&1
    make install > "$BUILD_ROOT/wx-install.log" 2>&1
fi

echo "deps ready in $DEPS"
