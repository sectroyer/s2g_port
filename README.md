# S2G_Port

S2G_Port is a launcher for **The Settlers II™ Gold Edition**: a native engine
in C++20 + SDL3 that plays the game with the data of **your own copy**. No
emulator is needed. S2G_Port contains **no game data** (no graphics, sounds,
music, maps, texts, videos or tables of the game's rules): it reads them from
the original installation you point it at. A few tables exist only inside the
game's program; they are imported from your own `S2.EXE` on the first start
(see [docs/formats/exe_tables.md](docs/formats/exe_tables.md)).

> The Settlers™ and The Settlers II™ are trademarks of their respective
> owners (Ubisoft Entertainment / Blue Byte). S2G_Port is an independent fan
> project, not affiliated with or endorsed by them. To play you need a legally
> owned copy of The Settlers II™ Gold Edition.

See [PLAN.md](PLAN.md) for architecture and milestones, [STATUS.md](STATUS.md) for current progress, and
[docs/formats/](docs/formats/README.md) for the data file formats and
[docs/rules/](docs/rules/README.md) for the game rules.

## Building (macOS, MacPorts)

```sh
sudo port install SDL3 cmake
cmake -S . -B build -DCMAKE_PREFIX_PATH=/opt/local
cmake --build build -j
```

Debug builds enable AddressSanitizer and UBSan (`-DS2_SANITIZE=OFF` to disable).
To play, use a release build, which is about 15 times faster:

```
cmake -S . -B build-release -DCMAKE_PREFIX_PATH=/opt/local -DCMAKE_BUILD_TYPE=Release
cmake --build build-release -j
build-release/src/s2g          # the introduction, the title and the main menu
```

## Building (Linux)

Checked on Debian-based systems (Kali rolling, arm64) with GCC 13 and Clang 16:

```sh
sudo apt install build-essential cmake ninja-build pkg-config libsdl3-dev
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-release
build-release/src/s2g --game-dir /path/to/your/game
```

Music plays through the port's own synthesizer (SDL audio, e.g. PipeWire or
PulseAudio). The tables imported from S2.EXE are cached in
`~/.local/share/s2g`. If the system's preload list puts a library in every
program, a sanitizer build's tests need `ASAN_OPTIONS=verify_asan_link_order=0`.

## Building (iOS / iPadOS)

Checked with Xcode 16 for iOS 12 and newer (an iPad mini 2). SDL3 is built
for iOS first, from its source:

```sh
cmake -S SDL3-3.4.20 -B sdl-build -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DSDL_SHARED=OFF -DSDL_STATIC=ON -DCMAKE_INSTALL_PREFIX=$PWD/sdl-install
cmake --build sdl-build --config Release -- -sdk iphoneos
cmake --install sdl-build --config Release

cmake -S . -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DSDL3_DIR=$PWD/sdl-install/lib/cmake/SDL3 -DS2_IOS_TEAM=<your team id> \
  -DS2_BUILD_TESTS=OFF -DS2_BUILD_TOOLS=OFF -DS2_SANITIZE=OFF
```

Then open `build-ios/s2g_port.xcodeproj`, choose the `s2g` scheme and your
device, and run (a free Apple ID works: the app then runs for 7 days and the
device must trust the developer once, in Settings, General, Device
Management). Before iOS 13 the system's C++ library has no
`std::filesystem`; the bundled ghc::filesystem (MIT) stands in.

The game's files are copied into the app: connect the device, open it in
Finder (or iTunes), choose Files and drop your Settlers II folder (the one
with DATA and GFX) onto S2G_Port. The app finds it there on its next start.

The whole way to a running iPad, step by step (the home screen icon made from
your game files with `tools/ios_icon.sh`, Xcode's support files for iOS 12,
signing with a free Apple ID, copying the game with its music prepared by
`s2dump ios-folder`, renewing after 7 days), is in
[docs/ios.md](docs/ios.md).

`-DS2_IOS_FRAMEWORK=ON` builds the game as a framework for embedding in
another app (`S2G_Port.framework`) instead of as an app: see docs/ios.md,
"As a framework".

## Pointing the port at your game

Any of (first match wins):

1. `--game-dir /path/to/settlers2` (add `--save-game-dir` to remember it)
2. environment variable `S2_GAME_DIR`
3. `game_dir=/path` in `~/Library/Application Support/s2g_port/config.ini`

The directory is the one containing `DATA/` and `GFX/`. File names are matched
case-insensitively.

`--documents DIR` keeps everything the port writes under one folder, for a
portable install or for embedding: settings, saved games and the game's
tables go to `DIR/S2G_Port/` (also the `config.ini` above), and when no game
folder is set the game is looked for in `DIR` and up to two folders below it
before asking. The layout is the same as in the iOS app's files, so such a
folder can be copied to and from a device as it is.

### The GOG edition on a Mac

GOG sells the game as a Windows installer, but it is not run: it is only
unpacked. Download the offline installer (`setup_the_settlers_2_gold_….exe`)
from your GOG account in the browser, then:

```sh
sudo port install innoextract        # or: brew install innoextract
innoextract -d ~/Games/settlers2 setup_the_settlers_2_gold_*.exe
```

and choose `~/Games/settlers2` as the game folder. The GOG edition has no
`WORLDS` folder of extra maps; everything else is the same.

The GOG edition also has an image of the game's CD with its music as CD
audio. S2G_Port converts those tracks into MP3 files once, on its first
start (a few seconds, in the background), and plays them instead of the
MIDI songs (`--midi-music` to keep the songs). A rip of your own CD (`.cue`
and `.bin`) in the game folder works the same way. See
[docs/formats/cd_audio.md](docs/formats/cd_audio.md).

## The macOS application

On macOS the build also makes `S2G_Port.app` (in `build-release/src/`), with
SDL3 inside it, to start from the Finder or copy anywhere
(`-DS2_BUNDLE_SDL=OFF` leaves SDL out: the application then uses the system's
SDL3, e.g. MacPorts' in `/opt/local`, and runs only where that is installed).
On its first start it asks for the game folder (the one with `DATA` and `GFX`)
and remembers it.
The application comes without an icon (it carries no game graphics); on its
first start with the game it gives itself one, the headquarters from your
copy of the game, as the Finder icon of `S2G_Port.app`.

Next to it the build makes `S2G_Editor.app`, the map editor (the game's editor
was a program of its own too); it shares the game folder setting and gives
itself the editor's terrain button as icon.

## The map editor

`S2G_Editor.app`, or `s2g --editor` (`--map FILE` to open a map), is the
game's map editor: its screen, windows and tools, and the same rules for what
it computes (see [docs/rules/editor.md](docs/rules/editor.md)).

- The toolbar: height, terrain, trees, resources, landscape objects, animals,
  start positions; building-quality display, overview, new world, options.
  Each tool has its window of choices; any number of windows stay open,
  where you drag them.
- The mouse: hold the left button to work (Shift lowers or removes, Ctrl or
  Cmd erases, Alt also works on occupied nodes); another button drags the
  map, the wheel zooms.
- Keys: 1–4 the brush size, F5 height, F6 terrain, F7 trees, F8 resources,
  F9 objects, F10 animals, F11 start positions, F4 new world, F3 load, F2
  save, F12 test, L the overview, Space building quality, arrows scroll,
  Esc closes the top window, Alt+Q leaves.
- Options: the world's name and author (in the game's own letters, e.g. the
  Polish edition's), load, save, the world test, a picture of the whole map.

Maps are saved into the user's folder (`~/Library/Application
Support/s2g/s2g/worlds` on macOS, the matching folder elsewhere) and appear
with the own maps in unlimited play; pictures are saved there as BMP.

## Playing

Mouse: click a free node for the building menu, a flag or building for its
window; drag (or swipe with two fingers) to scroll; the wheel or a pinch
zooms. The menu bar at the bottom opens the map, the building sites, the main
selection and goes home; the pigeon next to it is the post.

The keys are the original game's (its own list: F8 in the game):

| Key | |
|---|---|
| Space | show or hide the building sites |
| P, Pause | pause |
| H | go to the headquarters |
| B | back to where the view was before the last jump |
| N | the post (letters); in it Delete, G (go there), + / - (next, previous) |
| L | the map |
| M | the main selection |
| C / S | the houses' names / their status (site progress, productivity) on the map |
| Esc, Alt-W | close the topmost window; with none open, the main menu |
| Alt-Q | quit |
| F1 / F2 | load / save a game |
| F8 / F9 | the keyboard layout / the ReadMe |
| F10 / F11 | the CD player / the MIDI player (also in the options; on a Mac F11 may show the desktop: Fn-F11, or the options) |
| V | acceleration: double speed on or off (the game's cheat, *winter*, then Alt+1 … 6: 1, 2, 5, 10, 25 or 100 times) |
| Z (or Y) | the game's zoom: the view at twice its size, or back |
| I | the game's help line: a small window showing the tooltip of what the pointer is over |
| F12 | the options |
| arrows, + / - | scroll, zoom |

S2G_Port's own:

| Key | |
|---|---|
| T | the statistics |
| F5 / F6 | quick save / quick load |
| F3, [ ], click | build mode: pick a building type, place it |
| Backspace | take back the last piece of a road being laid out |
| Page Up / Down | scroll a text window |

A game saved by the original game can be carried on (not everything comes
across yet: figures under way start afresh):

```sh
s2g --original-save /path/to/game/SAVE/WORLD909.DAT
```


## Tools

```sh
build/tools/s2dump verify                    # parse every asset file
build/tools/s2dump info DATA/MAPBOBS.LST     # describe one file
build/tools/s2dump export DATA/IO/IO.IDX out # export to PNG/WAV/TXT
build/tools/s2dump export-all out
build/tools/s2dump ios-folder ios-game          # game files + converted CD music for an iPad
build/tools/s2cdmusic /path/to/game music   # the CD's music into MP3 files
```

## Tests

```sh
build/tests/s2tests                          # format and data structure tests
S2_GAME_DIR=/path/to/game build/tests/s2tests  # plus the game rules and checks against real data
S2_ORIGINAL_SAVES=/path/to/SAVE ...          # plus a game saved by the original (slot 909)
```

## Thanks

[Return to the Roots](https://www.rttr.info/), the long-standing open-source
Settlers II™ engine (GPL), documented much of the game's data first: many of
the facts S2G_Port uses agree with theirs, listed in
[docs/rttr.md](docs/rttr.md). S2G_Port takes no code from it.

## License

S2G_Port is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later
version (see [LICENSE](LICENSE)). It contains no data of the original game;
The Settlers II™ data stays the property of its owners and is only read from
the player's own copy.

Included libraries, under their own licences (each in its folder in
`third_party/`): doctest (MIT), ghc::filesystem (MIT, iOS before 13 only), stb_image_write (public domain / MIT),
shine, the MP3 encoder (LGPL 2.0 or later), and minimp3, the MP3 decoder
(CC0).
