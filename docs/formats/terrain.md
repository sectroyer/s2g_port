# Terrain atlas, terrain ids and map objects — partial

How map layers 1, 2, 4 and 5 (see [map.md](map.md)) turn into pictures.
Verified by rendering maps of all three landscape sets; items marked *open*
still need confirmation against the original's behaviour.

## Landscape sets

| map header byte 34 | set | palette | atlas | object sprites |
|---|---|---|---|---|
| 0 | greenland | `GFX/PALETTE/PAL5.BBM` | `GFX/TEXTURES/TEX5.LBM` | `DATA/MAP_0_Z.LST` |
| 1 | wasteland | `PAL6.BBM` | `TEX6.LBM` | `DATA/MAP_1_Z.LST` |
| 2 | winter | `PAL7.BBM` | `TEX7.LBM` | `DATA/MAP_2_Z.LST` |

The game loads `DATA/MAP_<set>_<Y|Z>.LST`. `Z` is the full sprite set; `Y` is a
reduced set for low-memory machines (every other tree animation frame is
missing, 340 sprites fewer). `MAP0?.LST` and `MAPBOBS*.LST` are older copies
(`MAP_0_Z` differs from `MAP00` in 17 slots).

## Geometry

Nodes are 56 px apart horizontally and 28 px vertically; odd rows are shifted
right by 28 px. A node is raised by `altitude * 5` px. Each node owns two
triangles:

- layer 1, upward triangle: the node, its bottom-left and bottom-right neighbours
- layer 2, downward triangle: the node, its right neighbour, its bottom-right neighbour

Bottom neighbours of `(x, y)`: even `y` → `(x-1, y+1)` and `(x, y+1)`; odd `y` →
`(x, y+1)` and `(x+1, y+1)`. Maps wrap around in both directions.

## Lighting

Layer 12 holds one shade value per node, 0..128 with 64 = neutral (row 64 of
`DATA/TEXTURES/GOURAUD.DAT` is the identity). `GOURAUD.DAT` is a 256×256 table
`[shade][color] -> color`; its average brightness ratio is 0.485 at shade 0,
1.0 at 64 and 1.366 at 128, almost linear on each side.

## Terrain table

Every terrain id has a fixed entry (same for all landscape sets): a terrain
*group*, an edge style per landscape set, an "unlit" flag and texture
coordinates for both triangle orientations, in atlas pixels (stored as 8.8
fixed point). Square textures use a 32×32 region at the top-left of their
48×48 atlas slot; water and lava map onto 56×56 diamonds, rotated so the
node's corner samples the diamond's left (upward triangle) or bottom
(downward triangle) corner. Unlit terrains are drawn at neutral light
regardless of the shading layer.

| id | greenland name | group | edge style (G/W/S) | unlit | upward triangle (node, BR, BL) | downward triangle (node, R, BR) |
|---|---|---|---|---|---|---|
| 0x00 | savannah | 1 | 3/3/3 |  | (16,96.1) (31.9,127.9) (0.1,127.9) | (0.1,96.1) (31.9,96.1) (16,127.9) |
| 0x01 | mountain 1 | 2 | 1/3/1 |  | (16,48.1) (31.9,79.9) (0.1,79.9) | (0.1,48.1) (31.9,48.1) (16,79.9) |
| 0x02 | snow | 4 | 0/0/4 |  | (16,0.1) (31.9,31.9) (0.1,31.9) | (0.1,0.1) (31.9,0.1) (16,31.9) |
| 0x03 | swamp | 5 | 3/0/4 |  | (112,0.1) (127.9,31.9) (96.1,31.9) | (96.1,0.1) (127.9,0.1) (112,31.9) |
| 0x04 | desert 1 | 6 | 2/2/2 |  | (64,0.1) (79.9,31.9) (48.1,31.9) | (48.1,0.1) (79.9,0.1) (64,31.9) |
| 0x05 | water | 7 | 4/1/4 | yes | (193.5,75.5) (219.5,49.5) (245.5,75.5) | (219.5,102.5) (193.5,76.5) (245.5,76.5) |
| 0x06 | water (buildable) | 8 | 4/4/4 | yes | (193.5,75.5) (219.5,49.5) (245.5,75.5) | (219.5,102.5) (193.5,76.5) (245.5,76.5) |
| 0x07 | desert 2 | 9 | 2/2/2 |  | (64,0.1) (79.9,31.9) (48.1,31.9) | (48.1,0.1) (79.9,0.1) (64,31.9) |
| 0x08 | meadow 1 | 0 | 3/3/3 |  | (64,96.1) (79.9,127.9) (48.1,127.9) | (48.1,96.1) (79.9,96.1) (64,127.9) |
| 0x09 | meadow 2 | 0 | 3/3/3 |  | (112,96.1) (127.9,127.9) (96.1,127.9) | (96.1,96.1) (127.9,96.1) (112,127.9) |
| 0x0A | meadow 3 | 0 | 3/3/3 |  | (160,96.1) (175.9,127.9) (144.1,127.9) | (144.1,96.1) (175.9,96.1) (160,127.9) |
| 0x0B | mountain 2 | 3 | 1/3/1 |  | (64,48.1) (79.9,79.9) (48.1,79.9) | (48.1,48.1) (79.9,48.1) (64,79.9) |
| 0x0C | mountain 3 | 2 | 1/3/1 |  | (112,48.1) (127.9,79.9) (96.1,79.9) | (96.1,48.1) (127.9,48.1) (112,79.9) |
| 0x0D | mountain 4 | 3 | 1/3/1 |  | (160,48.1) (175.9,79.9) (144.1,79.9) | (144.1,48.1) (175.9,48.1) (160,79.9) |
| 0x0E | steppe | 10 | 2/2/3 |  | (16,144.1) (31.9,175.9) (0.1,175.9) | (0.1,144.1) (31.9,144.1) (16,175.9) |
| 0x0F | flower meadow | 0 | 3/3/3 |  | (160,0.1) (175.9,31.9) (144.1,31.9) | (144.1,0.1) (175.9,0.1) (160,31.9) |
| 0x10 | lava | 11 | 2/4/0 | yes | (193.5,131.5) (219.5,105.5) (245.5,131.5) | (219.5,158.5) (193.5,132.5) (245.5,132.5) |
| 0x11 | none | 12 | 2/2/2 |  | (1,254) (0,254) (0,255) | (1,254) (0,254) (0,255) |
| 0x12 | mountain meadow | 8 | 1/0/0 |  | (64,144.1) (79.9,175.9) (48.1,175.9) | (48.1,144.1) (79.9,144.1) (64,175.9) |
| 0x13 | water (no ships) | 13 | 4/4/4 | yes | (193.5,75.5) (219.5,49.5) (245.5,75.5) | (219.5,102.5) (193.5,76.5) (245.5,76.5) |
| 0x14 | lava 2 | 11 | 2/2/0 | yes | (81,223.1) (95.9,237.9) (66.1,237.9) | (66.1,239.1) (95.9,239.1) (81,253.9) |
| 0x15 | lava 3 | 11 | 2/2/0 | yes | (114,223.1) (128.9,237.9) (99.1,237.9) | (99.1,239.1) (128.9,239.1) (114,253.9) |
| 0x16 | lava 4 | 11 | 2/2/0 | yes | (147,223.1) (161.9,237.9) (132.1,237.9) | (132.1,239.1) (161.9,239.1) (147,253.9) |

Terrain byte: low 6 bits = id. Id 0x11 maps to a single texel and draws
nothing useful. The other landscape sets keep the same ids, groups and texture
coordinates but have different artwork (e.g. id 2 is pack ice in winter).

## Atlas strips at x = 192 (index 0 = transparent)

| y | use |
|---|---|
| 0 | road type 1 (normal) |
| 16 | road type 2 |
| 32 | road type 3 (drawn unlit) |
| 160 | road on nodes whose downward-triangle terrain byte has bit 0x40 |
| 176 + 16·s | terrain edge style s = 0..4 (64×16 each) |

Edge style 4 is drawn unlit. In greenland the styles are 0 snow, 1 mountain,
2 desert, 3 meadow, 4 water.

## Terrain edges

For each triangle T and each of its three edges, with N the triangle on the
other side:

- if T and N have the same terrain id, nothing is drawn;
- if `blocked[group(T)][landscape][group(N)]` is 1, nothing is drawn;
- otherwise N's edge strip (style `edge[landscape]` of N) is drawn inside T: a
  triangle whose two edge corners take the strip's top row (u = 192 at the
  first corner, 255 at the second) and whose third corner is T's centre,
  taking the strip's bottom centre (224, top + 15). Its light is interpolated
  like the terrain (centre = average of T's corners).

So both sides of a border can carry the other terrain's fade. Edge order: the
upward triangle's edges are node→bottom-right, bottom-right→bottom-left,
bottom-left→node; the downward triangle's are node→right, right→bottom-right,
bottom-right→node. The 14×3×14 `blocked` table is in `src/world/terrain.cpp`.

## Colour cycling

The landscape palettes contain IFF `CRNG` chunks. Two have a non-zero rate and
animate the terrain: indices 240–247 (water) and 248–251 (lava). Rate unit:
16384 = 60 steps per second (water ≈ 7.9 steps/s, lava ≈ 6.2 steps/s in PAL5).
Each step shifts the colours one place up within the range.

## Map objects (layers 4 = index, 5 = type)

| type | meaning | decoding | sprite in `MAP_?_Z.LST` | shadow |
|---|---|---|---|---|
| 0x00 | nothing | | | |
| 0xC4–0xC6 | tree | species = `((index >> 6) & 3) + 4 * (type - 0xC4)` (0..8); frame = `index & 7` | `200 + species * 15 + frame` | sprite + 150 |
| 0xC8 | decoration | id = index | 0x00–0x0F → `500 + id`; 0x22–0x29 → `539 + id - 0x22`; others *open* (0x13, 0x14 occur) | sprite + 50 |
| 0xCC–0xCD | granite | kind = `type - 0xCC`; size = index (1..6) | `516 + kind * 6 + size - 1` | sprite + 50 |
| 0x80 | player HQ marker (*open*) | index = player | | |

The shadow offsets are a convention: decoration 0x0B (sprite 511) has no
shadow, and slot 561 holds an unrelated picture (a gate), so a renderer must
check that the shadow slot really is a shadow bitmap.

Each tree species has 15 sprites: 8 swaying frames of the grown tree, 4 growth
stages, 3 falling frames.
