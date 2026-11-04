# s2g_port

A native reimplementation of The Settlers II (Gold Edition) in C++20 + SDL3.
No emulator is needed. The original game data is **not** included: you need
your own copy of the game, and the port reads its files directly.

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

## Pointing the port at your game

Any of (first match wins):

1. `--game-dir /path/to/settlers2` (add `--save-game-dir` to remember it)
2. environment variable `S2_GAME_DIR`
3. `game_dir=/path` in `~/Library/Application Support/s2g_port/config.ini`

The directory is the one containing `DATA/` and `GFX/`. File names are matched
case-insensitively.

## The macOS application

On macOS the build also makes `Settlers2.app` (in `build-release/src/`), with
SDL3 inside it, to start from the Finder or copy anywhere. On its first start
it asks for the game folder (the one with `DATA` and `GFX`) and remembers it.

## Playing

Mouse: click a free node for the building menu, a flag or building for its
window; drag (or swipe with two fingers) to scroll; the wheel or a pinch
zooms. The menu bar at the bottom opens the map, the building sites, the main
selection and goes home; the pigeon next to it is the post.

| Key | |
|---|---|
| Space | show or hide the building sites |
| B, [ ], click | build mode: pick a building type, place it |
| Backspace | take back the last piece of a road being laid out |
| M | the map |
| N | the post (letters) |
| I | the inventory |
| S | the economy settings |
| T | the statistics |
| C | the campaign |
| H | back to the headquarters |
| P, Pause | pause |
| arrows, + / - | scroll, zoom |
| F5 / F9 | quick save / quick load |
| Esc | close the topmost window; with none open, the main menu |

## Tools

```sh
build/tools/s2dump verify                    # parse every asset file
build/tools/s2dump info DATA/MAPBOBS.LST     # describe one file
build/tools/s2dump export DATA/IO/IO.IDX out # export to PNG/WAV/TXT
build/tools/s2dump export-all out
```

## Tests

```sh
build/tests/s2tests                          # format unit tests
S2_GAME_DIR=/path/to/game build/tests/s2tests  # plus checks against real data
```
