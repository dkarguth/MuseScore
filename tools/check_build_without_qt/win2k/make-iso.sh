#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
#
# Puts a packaged Windows 2000 build (build.sh) on a CD image for a VM or a
# real machine, with batch files to run it and, optionally, some scores.
#
#   ARCH=sse2|nosse2 make-iso.sh [score.mscz...]
#
# The batch files open the first score given. Windows 2000 has neither Caladea
# nor DejaVu Serif, so they substitute Times New Roman.

set -e
. "$(dirname "$0")/arch.sh"

DIST="$BUILD_ROOT/dist"
ISO="$BUILD_ROOT/hymnviewer-$ARCH.iso"
STAGE="$BUILD_ROOT/iso"

[ -f "$DIST/hymn_viewer_wx.exe" ] || { echo "run build.sh first (ARCH=$ARCH)" >&2; exit 1; }

rm -rf "$STAGE"
cp -r "$DIST" "$STAGE"
FIRST=""
if [ $# -gt 0 ]; then
    mkdir -p "$STAGE/scores"
    for score in "$@"; do
        cp "$score" "$STAGE/scores/"
        [ -n "$FIRST" ] || FIRST="$(basename "$score")"
    done
fi

perl -e '
    my ($dir, $first) = @ARGV;
    my $score = $first ne "" ? "\"%~dp0scores\\$first\"" : "";
    my $sub = "--substitute \"Caladea=Times New Roman\"";
    sub bat {
        my ($file, @lines) = @_;
        open(my $fh, ">", "$dir/$file") or die "$file: $!\n";
        print $fh join("\r\n", "\@echo off", @lines), "\r\n";
        close($fh);
    }
    bat("run-viewer.bat",
        "rem Opens the viewer" . ($first ne "" ? " with $first" : ""),
        "start \"\" \"%~dp0hymn_viewer_wx.exe\" $sub $score");
    if ($first ne "") {
        bat("run-layout-test.bat",
            "rem Console test: lays out $first, writes SVG + PPM pages to %TEMP%\\hymn-test",
            "\"%~dp0score_layout_noqt.exe\" $score \"%TEMP%\\hymn-test\" $sub --png-dpi 100",
            "echo.", "echo Output: %TEMP%\\hymn-test", "pause");
    }
' "$STAGE" "$FIRST"

genisoimage -quiet -J -joliet-long -R -V "HYMNVIEW_$(echo "$ARCH" | tr a-z A-Z)" -o "$ISO" "$STAGE"
echo "$ISO ($(du -h "$ISO" | cut -f1))"
