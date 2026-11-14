#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Installs the signed iOS app on a USB-connected iPad or iPhone and, if given,
# copies a game folder (made by `s2dump ios-folder`) into the app's files.
# Works for every iOS version, also those Xcode 16 can no longer run apps on.
# Needs libimobiledevice's tools: sudo port install ideviceinstaller
#
#   tools/ios_install.sh [-u UDID] [-r] APP [GAME_FOLDER]
#
#   APP          the built S2G_Port.app (build/src/Release-iphoneos/S2G_Port.app)
#   GAME_FOLDER  optional; its contents go to the app's Documents (files of
#                the same name are replaced, others are kept)
#   -u UDID      the device, when more than one is connected (idevice_id -l)
#   -r           remove the app from the device first (after its saves are
#                safe on this Mac): with a free Apple ID iOS refuses to update
#                an app while three such apps are on the device. The game
#                folder must then be given again.
#
# The app's settings and saved games (Documents/S2G_Port; older versions kept
# them in Library/Application Support) are copied to this Mac before every
# install, into $S2G_IOS_BACKUP (default ~/Library/Application Support/
# S2G_Port/ios-backup)/<UDID>/<date>, and put back when the app on the device
# has none (after it was removed and installed again). The app is removed only
# when that copy worked.
set -e

udid=""
remove=""
while [ $# -gt 0 ]; do
    case "$1" in
        -u) udid="$2"; shift 2 ;;
        -r) remove=1; shift ;;
        *) break ;;
    esac
done
if [ $# -lt 1 ] || [ $# -gt 2 ]; then
    echo "usage: $0 [-u UDID] [-r] APP [GAME_FOLDER]" >&2
    exit 1
fi
app="$1"
game="$2"

for tool in idevice_id ideviceinstaller afcclient; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "$tool is missing: sudo port install ideviceinstaller" >&2
        exit 1
    fi
done
if [ ! -f "$app/Info.plist" ]; then
    echo "$app is not an app bundle" >&2
    exit 1
fi
if [ -n "$game" ] && [ ! -d "$game" ]; then
    echo "$game is not a folder" >&2
    exit 1
fi

devices=$(idevice_id -l)
if [ -z "$devices" ]; then
    echo "no device connected (connect it by USB, unlock it, tap Trust)" >&2
    exit 1
fi
if [ -z "$udid" ]; then
    if [ "$(echo "$devices" | wc -l)" -gt 1 ]; then
        echo "more than one device, choose one with -u:" >&2
        echo "$devices" >&2
        exit 1
    fi
    udid="$devices"
fi

bundle=$(plutil -extract CFBundleIdentifier raw "$app/Info.plist")
keep=S2G_Port
backups="${S2G_IOS_BACKUP:-$HOME/Library/Application Support/S2G_Port/ios-backup}/$udid"

# Runs afcclient commands (read from stdin) in the app's Documents, or with
# `container` in its whole container; prints the plain output.
afc() {
    afcclient -u "$udid" --documents "$bundle" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' | grep -v '^afc' || true
}
afc_container() {
    afcclient -u "$udid" --container "$bundle" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' | grep -v '^afc' || true
}
# The names in the app's Documents (nothing if the app is not installed).
documents() {
    printf 'ls Documents\nquit\n' | afc | sed 's/[[:space:]]*$//'
}
installed() {
    ideviceinstaller -u "$udid" list --user 2>/dev/null | grep -q "^$bundle,"
}
# Copies a local folder's contents into Documents/<target> file by file: `put -r` onto a
# folder that is already there would nest a second copy inside it, and the device's `rm`
# takes only empty folders.
put_folder() {
    {
        [ -n "$2" ] && echo "mkdir \"Documents/$2\""
        (cd "$1" && find . -mindepth 1 -type d) | sed 's|^\./||' | while read -r d; do
            echo "mkdir \"Documents/${2:+$2/}$d\""
        done
        (cd "$1" && find . -type f ! -name .DS_Store) | sed 's|^\./||' | while read -r f; do
            echo "put -f \"$1/$f\" \"Documents/${2:+$2/}$f\""
        done
        echo quit
    } | afc >/dev/null
}

# The saves and settings to this Mac first: Documents/S2G_Port, and Library
# (where versions before it kept them).
copied=0
if installed; then
    copy="$backups/$(date +%Y%m%d-%H%M%S)"
    mkdir -p "$copy"
    if documents | grep -qx "$keep"; then
        printf 'get -r "Documents/%s" "%s"\nquit\n' "$keep" "$copy/$keep" | afc >/dev/null
    fi
    printf 'get -r "Library/Application Support" "%s/library"\nquit\n' "$copy" | afc_container >/dev/null
    count=$(find "$copy" -type f | wc -l | tr -d ' ')
    echo "kept $count files of the app's settings and saved games in $copy"
    [ "$count" -gt 0 ] && copied=1
fi

if [ -n "$remove" ] && installed; then
    if [ "$copied" != 1 ]; then
        echo "not removing $bundle: its saves could not be copied to this Mac" >&2
        exit 1
    fi
    echo "removing $bundle from $udid"
    ideviceinstaller -u "$udid" uninstall "$bundle"
fi

echo "installing $bundle on $udid"
ideviceinstaller -u "$udid" install "$app"

# After a removal: the newest saves back (from Documents/S2G_Port, or an older version's Library).
if ! documents | grep -qx "$keep"; then
    # By exact name (`find -name`): on the Mac's case-insensitive disk a glob
    # would also take an older version's s2g_port folder (only its config).
    last=$(find "$backups" -mindepth 2 -maxdepth 2 -type d -name "$keep" 2>/dev/null | sort | tail -1)
    [ -z "$last" ] && last=$(find "$backups" -mindepth 4 -maxdepth 4 -type d -path "*/library/s2g/s2g" 2>/dev/null | sort | tail -1)
    if [ -n "$last" ]; then
        echo "putting back the settings and saved games from $last"
        put_folder "$last" "$keep"
    fi
fi

if [ -n "$game" ]; then
    echo "copying $game into the app's files"
    put_folder "$game" ""
fi
echo "app's files now:"
documents | sed 's/^/  /'
echo "done: start S2G_Port on the device"
