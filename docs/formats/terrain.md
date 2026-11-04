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

The game treats an object as one 16-bit value `type << 8 | index`. Bits 2..5 of
the type (`type & 0x3C`) select the class, the low 2 bits (`type & 3`) are a
sub-kind. Sprite numbers refer to `DATA/MAP_<set>_Z.LST`, where shadows are
stored 100 slots after their sprite (150 for trees).

| `type & 0x3C` | class | sprite | shadow |
|---|---|---|---|
| 0x04 (0xC4–0xC7) | tree: species = `(type & 3) << 2 \| index >> 6`, stage = `(index >> 4) & 3`, bit 3 = falling | grown (stage 3): `200 + 15·species + frame`, frame = `(index + clock) & 7`; growing: `208 + 15·species + stage`; falling: `211 + 15·species + stage` | sprite + 150 |
| 0x08 (0xC8–0xCB) | decoration, see table below | | |
| 0x0C (0xCC–0xCF) | granite: kind = `type & 3`, size = `index & 7` (1..6) | `515 + 6·kind + size` | sprite + 100 |
| 0x10 (0xD0–0xD3) | field (crops) | `532 + 5·(type & 3) + (index & 7)` | sprite + 100 |
| 0x14 (0xD4–0xD7) | short-lived object (stumps; never in map files, see [anim.md](anim.md)) | `500 + (index & 0x7F)` | sprite + 100 |
| 0x18 (0xD8–0xDB) | a geologist's sign: kind (iron, gold, coal, granite, water, nothing), size, time left | `680 + 3·kind + size` | |
| 0x1C (0xDC–0xDF) | fire of a burning building, index bits 0–4 time left, `type & 3` its size | `2500 + 8·size + frame` | |
| 0x20 (0xE0–0xE3) | ashes left by a fire | `2524 + size` | |
| 0x24 (0xE4–0xE7) | a ship being built: low nibble the stage (0..2), bits 4–7 the boards in it | BOOT_Z.LST `24 + 2·stage` | sprite + 1 |
| 0x80 marker | player HQ position in map files (*open*) | | |

Each tree species has 15 sprites: 8 swaying frames, 3 growth stages, 4 falling
frames. In low-memory mode (the `_Y` archives) the sway frame is `& 6`.

### Decorations (`type & 0x3C == 0x08`)

Per index (0x00–0x32): the archive (map sprites, or one of the mission sprite
sets `DATA/MIS<n>BOBS.LST`), a
sprite and a shadow number (map archive: + 500), whether it blocks building,
and whether it may be removed (the game clears removable decorations when the
node is needed).

| index | archive | sprite | shadow | blocks building | removable |
|---|---|---|---|---|---|
| 0x00 | map | 500 | 600 |  |  |
| 0x01 | map | 501 | 601 |  |  |
| 0x02 | map | 502 | 602 |  |  |
| 0x03 | map | 503 | 603 |  |  |
| 0x04 | map | 504 | 604 |  | yes |
| 0x05 | map | 505 | 605 |  | yes |
| 0x06 | map | 506 | 606 |  | yes |
| 0x07 | map | 507 | 607 |  | yes |
| 0x08 | map | 508 | 608 |  | yes |
| 0x09 | map | 509 | 609 |  | yes |
| 0x0A | map | 510 | 610 |  | yes |
| 0x0B | map | 511 | 611 | yes | yes |
| 0x0C | map | 512 | 612 |  | yes |
| 0x0D | map | 513 | 613 |  | yes |
| 0x0E | map | 514 | 614 |  | yes |
| 0x0F | map | 515 | 615 |  | yes |
| 0x10 | map | 542 | 642 |  | yes |
| 0x11 | map | 543 | 643 |  | yes |
| 0x12 | map | 544 | 644 |  | yes |
| 0x13 | map | 545 | 645 |  | yes |
| 0x14 | map | 546 | 646 |  | yes |
| 0x15 | MIS0BOBS | 0 | 1 | yes |  |
| 0x16 | map | 560 | 660 | yes |  |
| 0x17 | map | 561 | 661 | yes |  |
| 0x18 | MIS1BOBS | 0 | 1 | yes |  |
| 0x19 | MIS1BOBS | 2 | 3 | yes |  |
| 0x1A | MIS1BOBS | 4 | 5 | yes |  |
| 0x1B | MIS1BOBS | 6 | 7 | yes |  |
| 0x1C | MIS1BOBS | 8 | 9 | yes |  |
| 0x1D | MIS1BOBS | 10 | 11 | yes |  |
| 0x1E | MIS1BOBS | 12 | 13 | yes |  |
| 0x1F | MIS1BOBS | 20 | 21 | yes |  |
| 0x20 | MIS1BOBS | 22 | 23 | yes |  |
| 0x21 | MIS1BOBS | 30 | 31 | yes |  |
| 0x22 | map | 550 | 650 |  |  |
| 0x23 | map | 551 | 651 |  |  |
| 0x24 | map | 552 | 652 |  |  |
| 0x25 | map | 553 | 653 |  |  |
| 0x26 | map | 554 | 654 |  |  |
| 0x27 | map | 555 | 655 |  |  |
| 0x28 | map | 556 | 656 |  |  |
| 0x29 | map | 557 | 657 |  |  |
| 0x2A | map | 558 | 658 |  |  |
| 0x2B | map | 559 | 659 | yes |  |
| 0x2C | MIS2BOBS | 0 | 1 | yes |  |
| 0x2D | MIS2BOBS | 2 | 3 | yes |  |
| 0x2E | MIS2BOBS | 4 | 5 | yes |  |
| 0x2F | MIS2BOBS | 6 | 7 | yes |  |
| 0x30 | MIS2BOBS | 8 | 9 | yes |  |
| 0x31 | MIS3BOBS | 0 | 1 | yes |  |
| 0x32 | MIS4BOBS | 0 | 1 | yes |  |

Decoration 0x17 is the gate picture (sprite 561) and 0x0B the large mossy rock;
both block building.
