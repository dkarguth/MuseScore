#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
#
# Cross-builds the Qt-free engine, score_layout_noqt.exe and composer.exe
# for Windows 2000, then packages them with their resources into dist/.
#
#   ARCH=sse2|nosse2 tools/check_build_without_qt/win2k/build.sh
#
# Run make-deps.sh first (same ARCH).

set -e
. "$(dirname "$0")/arch.sh"

CMAKE="${CMAKE:-cmake}"
OUT="$BUILD_ROOT/build"
DIST="$BUILD_ROOT/dist"

[ -x "$DEPS/bin/wx-config" ] || { echo "run make-deps.sh first (ARCH=$ARCH)" >&2; exit 1; }

# HarfBuzz is downloaded by CMake; reuse an earlier download if there is one
if [ ! -d "$OUT/_deps/harfbuzz-src" ] && [ -d "$MU_ROOT/builds/noqt/_deps/harfbuzz-src" ]; then
    mkdir -p "$OUT/_deps"
    cp -r "$MU_ROOT/builds/noqt/_deps/harfbuzz-src" "$OUT/_deps/"
    [ -d "$MU_ROOT/builds/noqt/_deps/harfbuzz-subbuild" ] && cp -r "$MU_ROOT/builds/noqt/_deps/harfbuzz-subbuild" "$OUT/_deps/" || true
fi

"$CMAKE" -S "$MU_ROOT/tools/check_build_without_qt" -B "$OUT" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$WIN2K_DIR/toolchain-mingw-i686.cmake" \
    -DCMAKE_BUILD_TYPE=Release \
    -DWIN2K_ARCH_FLAGS="$ARCH_FLAGS" \
    -DWIN2K_DEPS="$DEPS" \
    -DWX_CONFIG="$DEPS/bin/wx-config" \
    -DFETCHCONTENT_FULLY_DISCONNECTED=OFF \
    > "$BUILD_ROOT/configure.log" 2>&1 || { tail -30 "$BUILD_ROOT/configure.log"; exit 1; }

ninja -C "$OUT" score_layout_noqt composer > "$BUILD_ROOT/build.log" 2>&1 \
    || { grep -E "error|Error" "$BUILD_ROOT/build.log" | head -40; exit 1; }

echo "composer build $(cat "$MU_ROOT/builds/composer-build-number" 2>/dev/null)"

# --- package ------------------------------------------------------------------
rm -rf "$DIST"
mkdir -p "$DIST"
for exe in score_layout_noqt composer; do
    $HOST-strip -o "$DIST/$exe.exe" "$OUT/$exe.exe"
done
# The engine's resources, laid out like the source tree (see noqt::EngineOptions)
perl "$WIN2K_DIR/copy-resources.pl" "$MU_ROOT" "$DIST/resources"
# Double-click to run (Windows has no Caladea, which the scores' texts use)
printf '@echo off\r\nstart "" "%%~dp0composer.exe" --substitute "Caladea=Times New Roman" %%*\r\n' > "$DIST/run-composer.bat"

"$WIN2K_DIR/check-imports.sh" "$DIST/composer.exe" "$DIST/score_layout_noqt.exe"
echo "packaged in $DIST ($(du -sh "$DIST" | cut -f1))"

# The package as a .zip (Windows Explorer unpacks it without extra software),
# holding one folder, composer-<arch>
ZIP="$BUILD_ROOT/composer-$ARCH.zip"
ZIP_STAGE="$BUILD_ROOT/zip"
rm -rf "$ZIP_STAGE" "$ZIP"
mkdir -p "$ZIP_STAGE"
cp -r "$DIST" "$ZIP_STAGE/composer-$ARCH"
(cd "$ZIP_STAGE" && zip -q -r -9 "$ZIP" "composer-$ARCH")
rm -rf "$ZIP_STAGE"
echo "zipped as $ZIP ($(du -h "$ZIP" | cut -f1))"
