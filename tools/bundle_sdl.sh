#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Puts the SDL3 library into the app bundle and points the program at it:
# bundle_sdl.sh <app>/Contents/MacOS/<exe> <path of libSDL3.dylib>
set -e
exe="$1"
lib="$2"
frameworks="$(dirname "$exe")/../Frameworks"
mkdir -p "$frameworks"
# The name the program links it by (e.g. /opt/local/lib/libSDL3.0.dylib).
old="$(otool -L "$exe" | awk '/libSDL3/ {print $1; exit}')"
name="$(basename "${old:-$lib}")"
case "$old" in @rpath/*) old="";; esac
cp -fL "$lib" "$frameworks/$name"
chmod u+w "$frameworks/$name"
install_name_tool -id "@rpath/$name" "$frameworks/$name"
# The program uses the bundled one.
[ -n "$old" ] && install_name_tool -change "$old" "@rpath/$name" "$exe"
install_name_tool -add_rpath "@executable_path/../Frameworks" "$exe" 2>/dev/null || true
# Changed binaries must be signed again (ad hoc) to run on Apple silicon.
codesign --force -s - "$frameworks/$name"
codesign --force -s - "$(dirname "$exe")/../.."
