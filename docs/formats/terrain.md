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

## Atlas layout (256×256, same grid in all three sets)

Square tiles are 48×48 at the positions below. Upward triangles use the tile's
top-centre, bottom-left and bottom-right corners; downward triangles use top-left,
top-right and bottom-centre. Water and lava are 56×56 diamonds: the upper half
maps onto upward triangles, the lower half onto downward ones.

| id | greenland name | atlas pos | kind | edge style |
|---|---|---|---|---|
| 0x00 | savannah | 0,96 | land | desert |
| 0x01 | mountain 1 | 0,48 | mountain | mountain |
| 0x02 | snow | 0,0 | snow (impassable) | snow |
| 0x03 | swamp | 96,0 | swamp | meadow |
| 0x04 | desert 1 | 48,0 | desert | desert |
| 0x05 | water | 192,48 diamond | water | water |
| 0x06 | water (buildable) | 192,48 diamond | water | water |
| 0x07 | desert 2 | 48,0 | desert | desert |
| 0x08 | meadow 1 | 48,96 | land | meadow |
| 0x09 | meadow 2 | 96,96 | land | meadow |
| 0x0A | meadow 3 | 144,96 | land | meadow |
| 0x0B | mountain 2 | 48,48 | mountain | mountain |
| 0x0C | mountain 3 | 96,48 | mountain | mountain |
| 0x0D | mountain 4 | 144,48 | mountain | mountain |
| 0x0E | steppe | 0,144 | land | desert |
| 0x0F | flower meadow | 144,0 | land | meadow |
| 0x10 | lava | 192,104 diamond | lava | — |
| 0x12 | mountain meadow | 48,144 | land | meadow |
| 0x13 | water (no ships) | 192,48 diamond | water | water |
| 0x14–0x16 | lava 2–4 | 192,104 diamond | lava | — |
| 0x22 | mountain (buildable) | 0,48 | mountain | mountain |

Terrain byte: low 6 bits = id, bit 0x40 = harbour. The other sets keep the same
ids and atlas positions but different artwork (e.g. id 2 is pack ice in winter).

Tiles smaller than 48×48 (the rest of the slot is background and must not be
sampled): wasteland 96,0 and 48,144 are 37×37; winter 0,0 and 96,0 are 37×37,
144,0 is 45×42, 0,144 is 44×41.

### Strips at x = 192, 64×16 each (index 0 = transparent)

| y | use |
|---|---|
| 0 | road: normal |
| 16 | road: stone (paved) |
| 32 | road: sea route (*open*) |
| 160 | road: mountain (*open*) |
| 176 | edge: snow |
| 192 | edge: mountain |
| 208 | edge: desert/steppe |
| 224 | edge: meadow |
| 240 | edge: water |

Edges: where two triangles with different edge styles meet, the style with the
higher priority (snow > mountain > desert > meadow > water) draws its strip into
the neighbouring triangle, solid side on the shared edge. Priority order is
*open*; the current order gives results matching the original's look.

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
