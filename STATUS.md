# Status

Last updated: 2026-11-02. Overall: about 6–8% of the full port.

Milestone definitions are in [PLAN.md](PLAN.md).

| Milestone | Progress | Status |
|---|---|---|
| M0 Skeleton | 100% | Builds cleanly (C++20, SDL3, sanitizers), game-folder setting works (`--game-dir`, `S2_GAME_DIR`, config file), tests run. The app uses SDL's callback main loop (one step per frame, platform owns the loop), as the browser and iOS builds need. |
| M1 Formats | ~75% | Graphics, fonts, maps, text and archives all load: 370 asset files parse completely, including all 179 maps; 24,289 assets exported and checked visually. Formats documented in `docs/formats/`. Still to do: music conversion (XMIDI), the sound sample rate, mission scripts (`.RTX`), a few small lookup tables (`GOURAUD*.DAT`, `REMAP.DAT`, `ROM_ANIM.DAT`, `MASKS000.DAT`), and the meaning of some map layers. |
| M2 Map viewer | ~80% | `s2g` renders any map in all three landscape sets (greenland, wasteland, winter): original terrain textures (56×28 triangles, altitude), lighting curve taken from `GOURAUD.DAT`, soft terrain edges from the atlas edge strips, water and lava animation from the palettes' colour-cycling ranges, trees (animated), granite and decorations with shadows; map wraps around; drag/wheel/keys to scroll and zoom; `--screenshot` for automated image checks. Minimap (M toggles, click to jump). Layouts documented in `docs/formats/terrain.md`. Still to do: a few unmapped decoration ids (0x13, 0x14, 0x10–0x21), confirming terrain edge priorities and road strips against the original, animals placed on the map. |
| M3 Simulation core | 0% | Not started. |
| M4 Economy | 0% | Not started. |
| M5 Military | 0% | Not started. |
| M6 UI | 0% | Not started. |
| M7 Content (missions, AI, sound, music) | 0% | Not started. |
| M8 Polish | 0% | Not started. |
| M9 Web | 0% | Not started. |
| M10 iOS/iPadOS | 0% | Not started. |
