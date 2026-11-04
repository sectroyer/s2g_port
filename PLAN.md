# S2G_Port — a launcher for The Settlers II™ (Gold Edition)

Goal: a from-scratch C++ engine that plays The Settlers II™ with the player's own game data and needs no DOSBox.
Original copyrighted assets are **never** part of this repo; the user points the
port at an existing installation ("game dir") and assets are loaded from there in
their original formats. Missing/unsuitable assets may be recreated by us.

Targets: macOS first, then browser (Emscripten/WebAssembly), then iOS/iPadOS.
Windows/Linux/Android should come almost for free via SDL3.

## Stack

- C++20, CMake (>= 3.24)
- SDL3 (window, input, renderer, audio) — MacPorts on macOS, Emscripten port for web,
  Xcode build for iOS
- doctest (unit tests), stb_image_write (PNG export in tools) — vendored in `third_party/`
- Debug builds with AddressSanitizer + UBSan

## Architecture rules (keep every future target cheap)

1. **VFS**: all asset access goes through `s2::Vfs`. Desktop = directory path;
   web = files imported into OPFS/IndexedDB; iOS = folder imported via Files app.
   Case-insensitive lookup (assets are DOS 8.3 names with mixed case).
2. **Non-blocking main loop**: one `frame()` call per iteration, never blocks
   (required for Emscripten / iOS lifecycle).
3. **Deterministic single-threaded simulation**: fixed tick rate, integer/fixed-point
   math only, seeded PRNG, no wall-clock or pointer-dependent logic. Enables
   replays, save games, lockstep multiplayer and golden tests.
4. **Plain-data game state**: entities live in pools and reference each other by
   ID, never by raw pointer. Serialization = dumping the pools.
5. **Input abstraction**: mouse, touch and gestures are translated into commands;
   game logic never reads raw devices. Simulation only consumes commands.
6. **Layering**: `formats` (pure parsing, no SDL) → `assets` (decoded, cached) →
   `sim` (no SDL, no rendering) → `render`/`audio`/`ui` → `app` (platform glue).
7. **Resolution independence**: UI laid out in logical units, scaled for HiDPI,
   notches and split view.

## Repository layout

```
s2g_port/
  CMakeLists.txt
  cmake/                  toolchain/helper modules
  src/
    formats/              libs2formats: LST/BOB/BBM/LBM/IDX+DAT/WLD/SWD/ENG/RTX/FNT/XMIDI
    core/                 VFS, config, logging, PRNG, fixed-point
    assets/               asset manager: decoding, palettes, player colors, atlases
    sim/                  deterministic game simulation
    render/               terrain + sprite rendering on SDL_Renderer
    audio/                sound effects, XMIDI → MIDI, software synth
    ui/                   windows, widgets, fonts, menus
    app/                  main loop, platform glue (desktop/web/ios)
  tools/
    s2dump/               inspect and export assets (PNG/WAV/MID/JSON)
  tests/                  doctest unit tests (assets-dependent tests skip if no game dir)
  third_party/            vendored single-header libs
```

`../s2g_test/` is the test workspace: tool outputs, dumped assets, screenshots,
golden files and test-run artifacts. It is not part of the repo.

## Game-dir configuration

Resolution order: `--game-dir <path>` → `S2_GAME_DIR` env → config file
(`~/Library/Application Support/s2g_port/config.ini` on macOS) → first-run prompt.
On startup the dir is validated (required files present: `DATA/RESOURCE.DAT`,
`DATA/IO/IO.DAT`, `GFX/PALETTE/PAL5.BBM`, map/bob LSTs, ...), with a clear error
listing what's missing.

## Asset formats (all little-endian, verified against this installation)

| Files | Format |
|---|---|
| `*.LST` | Blue Byte archive: `u16 0x4E20`, `u32 count`, per item `u16 used`, `u16 bobtype` + payload |
| bobtype 1 | sound (WAV/XMIDI/MIDI) |
| bobtype 2 | RLE bitmap |
| bobtype 3 | font (glyphs of player/RLE bitmaps) |
| bobtype 4 | player-color bitmap (settlers, flags…) |
| bobtype 5 | palette (256×RGB) |
| bobtype 7 | shadow bitmap |
| bobtype 14 | raw bitmap |
| `*.IDX` + `*.DAT` | named index (16-char names + offsets) into a DAT of bob items |
| `*.BOB` | carrier/job animation sets (shared bodies + overlays + link table) |
| `*.BBM`, `*.LBM` | IFF FORM PBM / ILBM (palettes, textures, backgrounds) |
| `*.WLD`, `*.SWD` | maps: `WORLD_V1.0` header + 14 typed layers |
| `*.ENG` | text archive: header + string offset table |
| `*.RTX` | mission scripts (INI-like, plain text) |
| `*.FNT` | bitmap fonts |
| `SNG_*.DAT` | XMIDI (IFF FORM XDIR) music |
| `GOURAUD*.DAT` | 256×256 lighting lookup tables |

## Milestones

**M0 — Skeleton** — CMake, SDL3, doctest, sanitizers, VFS, game-dir config,
`s2dump` stub, empty window that clears and exits cleanly.

**M1 — Formats** — parsers for every format above with unit tests; `s2dump`
exports everything to PNG/WAV/MID/JSON into `s2g_test/dump/`. Exit criterion: every
file in the installation parses without error, exports look correct.

**M2 — Map viewer** — load WLD/SWD, render triangle terrain with original
textures + gouraud shading, terrain transitions, trees/stones/objects with
animation, scrolling and zoom, minimap. Mouse and touch drag.

**M3 — Simulation core** — world nodes, building quality calculation, flags,
roads, construction sites, HQ, territory; fixed-tick loop; command queue;
save/load of the state; replay determinism test.

**M4 — Economy** — carriers and ware transport (flag-to-flag routing), all
production buildings and jobs with their animations, distribution/transport
priorities, inventory, tools, food chains, geologists, ships later.

**M5 — Military** — soldiers, ranks, military buildings, territory expansion,
attacks/defense, catapults, settings.

**M6 — UI** — original-style windows from IO.DAT, fonts, building menus, action
window, statistics, settings, main menu, mission briefings, localization (ENG
texts, plus Polish where available).

**M7 — Content** — campaign missions (RTX scripting), free-play maps, AI
opponents, sound effects and music (XMIDI → MIDI → software synth).

**M8 — Polish** — save games UI, performance, HiDPI, keyboard shortcuts.

**M9 — Web** — Emscripten build, OPFS asset import, audio unlock, deploy page.

**M10 — iOS/iPadOS** — Xcode project, touch gestures, Files-app import,
lifecycle autosave.

## Testing

- Unit tests for every parser (synthetic data, always run) and integration tests
  against the real game dir (skipped when `S2_GAME_DIR` is unset).
- Golden-image tests for renderers (output to `s2g_test/golden/`).
- Determinism tests: run N ticks twice from the same seed, compare state hashes.

## References

- Return To The Roots (libsiedler2, s25client) — used **only as documentation** of
  file formats and game rules; no code copied (GPL).
