# Status

Last updated: 2026-11-02. Overall: about 3–5% of the full port.

Milestone definitions are in [PLAN.md](PLAN.md).

| Milestone | Progress | Status |
|---|---|---|
| M0 Skeleton | ~90% | Builds cleanly (C++20, SDL3, sanitizers), game-folder setting works (`--game-dir`, `S2_GAME_DIR`, config file), tests run. Still missing: the main loop isn't yet split into one step per frame (needed for the browser and iOS). |
| M1 Formats | ~75% | Graphics, fonts, maps, text and archives all load: 370 asset files parse completely, including all 179 maps; 24,289 assets exported and checked visually. Formats documented in `docs/formats/`. Still to do: music conversion (XMIDI), the sound sample rate, mission scripts (`.RTX`), a few small lookup tables (`GOURAUD*.DAT`, `REMAP.DAT`, `ROM_ANIM.DAT`, `MASKS000.DAT`), and the meaning of some map layers. |
| M2 Map viewer | 0% | Next up: terrain with original textures and lighting, trees and stones, scrolling and zoom, minimap. |
| M3 Simulation core | 0% | Not started. |
| M4 Economy | 0% | Not started. |
| M5 Military | 0% | Not started. |
| M6 UI | 0% | Not started. |
| M7 Content (missions, AI, sound, music) | 0% | Not started. |
| M8 Polish | 0% | Not started. |
| M9 Web | 0% | Not started. |
| M10 iOS/iPadOS | 0% | Not started. |
