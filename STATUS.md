# Status

Last updated: 2026-11-03. Overall: about 18% of the full port.

Milestone definitions are in [PLAN.md](PLAN.md).

| Milestone | Progress | Status |
|---|---|---|
| M0 Skeleton | 100% | Builds cleanly (C++20, SDL3, sanitizers), game-folder setting works (`--game-dir`, `S2_GAME_DIR`, config file), tests run. The app uses SDL's callback main loop (one step per frame, platform owns the loop), as the browser and iOS builds need. |
| M1 Formats | ~75% | Graphics, fonts, maps, text and archives all load: 370 asset files parse completely, including all 179 maps; 24,289 assets exported and checked visually. Formats documented in `docs/formats/`. Still to do: music conversion (XMIDI), the sound sample rate, mission scripts (`.RTX`), a few small lookup tables (`GOURAUD*.DAT`, `REMAP.DAT`, `ROM_ANIM.DAT`, `MASKS000.DAT`), and the meaning of some map layers. |
| M2 Map viewer | ~93% | `s2g` renders any map in all three landscape sets (greenland, wasteland, winter): original terrain textures (56×28 triangles, altitude), lighting curve taken from `GOURAUD.DAT`, terrain textures and edge blending use the game's own terrain table and edge rules, water and lava animation from the palettes' colour-cycling ranges, trees (animated), granite, decorations, fields and landscape objects with the game's own sprite selection and decoration table; map wraps around; drag/wheel/keys to scroll and zoom; `--screenshot` for automated image checks. Minimap (M toggles, click to jump). Roads and flags drawn like the original (road strips and quads, nation flag sprites with shadows and player colour). Layouts documented in `docs/formats/terrain.md`. Still to do: animated special objects (classes 0x18–0x24), mission-specific decoration sprites, animals placed on the map. |
| M3 Simulation core | ~70% | World model with the original node layers and 6-direction neighbourhood; player start positions from the maps' HQ markers; building quality (flag/hut/house/castle/mine) implemented from the original rule and matching the stored layer of all 179 maps exactly; flags (placement rules) and roads (road layer, terrain steps, route search, placement with quality updates); documented in `docs/rules/`. road network (flag and road records linked per direction like the original, road creation with the game's error cases, flag placement at road ends, removable decorations cleared). road removal like the original; deterministic game loop: seeded RNG, command queue by tick (place flag, build road, remove road), state hash, and the original's timing (60 Hz clock, about 8 steps per second, documented in `docs/rules/timing.md`). The app runs the game at the original speed; clicking places flags and builds roads through commands (`--demo` builds a few). territory: owner and influence layers, the original building-type table (territory and view radii), land spreading from headquarters at every start position, border markers drawn, flags and roads limited to own land (`docs/rules/territory.md`); building records with the headquarters and its original starting stock at every start position; construction sites placed with the game's size rule and flag (Shift+click in the app) (`docs/rules/buildings.md`). Still to do: interactive step-by-step road building, construction progress (needs builders and wares: M4), exact territory helpers (border-node bit, removal of objects outside land), save/load. |
| M4 Economy | 0% | Not started. |
| M5 Military | 0% | Not started. |
| M6 UI | 0% | Not started. |
| M7 Content (missions, AI, sound, music) | 0% | Not started. |
| M8 Polish | 0% | Not started. |
| M9 Web | 0% | Not started. |
| M10 iOS/iPadOS | 0% | Not started. |
