#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Makes the home screen icons (iPad and iPhone) from the player's own game files: the
# macOS build of s2g draws the headquarters picture (--write-icon), sips scales it.
#   tools/ios_icon.sh S2G_BINARY GAME_DIR OUT_DIR
# Then configure the iOS build with -DS2_IOS_ICON_DIR=OUT_DIR.
set -e
if [ $# -ne 3 ]; then
    echo "usage: $0 S2G_BINARY GAME_DIR OUT_DIR" >&2
    exit 1
fi
mkdir -p "$3"
"$1" --game-dir "$2" --write-icon "$3/icon.bmp"
for spec in Icon76.png:76 Icon76@2x.png:152 Icon83.5@2x.png:167 Icon60@2x.png:120 Icon60@3x.png:180; do
    sips -s format png -z "${spec#*:}" "${spec#*:}" "$3/icon.bmp" --out "$3/${spec%%:*}" >/dev/null
done
rm -f "$3/icon.bmp"
echo "icons in $3"
