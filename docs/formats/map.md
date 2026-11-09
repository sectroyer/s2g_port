# Maps (WLD / SWD) — verified (layout), partial (layer semantics)

Files: `DATA/MAPS*/*.WLD` (campaign, world campaign, extra maps), `WORLDS/*.SWD`
(free play). Both use the same format. All 179 shipped maps parse with this
description.

## Header (2352 bytes)

```
off   size
0     10    "WORLD_V1.0"
10    20    title, NUL-padded                                     (*)
30    2     width                                                  (*)
32    2     height                                                 (*)
34    1     landscape set (0 = greenland, 1 = wasteland, 2 = winter)
35    1     player count
36    20    author, NUL-padded
56    14    u16 hqX[7]   (0xFFFF = no player)
70    14    u16 hqY[7]
84    1     unknown
85    7     u8 nation per player
92    2250  250 area records × 9 bytes: u8 kind, u16 x, u16 y, u32 size
2342  10    u16 0x2711, u32 0, u16 width, u16 height
```

(*) Localized titles in this edition may be longer than 20 bytes and overwrite
the width/height fields (e.g. `MISS201.WLD`, `MISS203.WLD`). The authoritative
dimensions are the ones at offset 2342 (and in every layer header).

## Writing

The port writes maps in this format too (`writeMap`). Reading and writing
again gives all 179 shipped maps back byte for byte, because three header
fields are kept as stored while the map's text and size are unchanged: the
title and author fields carry old bytes after their terminating NUL (54
maps), and the size at offset 30 is zero in 6 of the Polish campaign maps
(the authoritative size is at 2342). Byte 84 and the 250 area records are
kept as read.

## After the layers

A list of the map's animals follows the layers: 5-byte entries
`u8 value, u16 x, u16 y`, ending with a single `0xFF`. The values are the
same as layer 6; see [../rules/animals.md](../rules/animals.md).

## Layers

14 layers follow, each:

```
u16  0x2710
u32  0
u16  width, height
u16  1
u32  size = width * height
u8   data[size]              one byte per map node, row-major
```

| # | meaning |
|---|---|
| 0 | altitude |
| 1 | terrain of the upward triangle (node, bottom-left, bottom-right neighbours) |
| 2 | terrain of the downward triangle (node, right, bottom-right neighbours) |
| 3 | roads (editor/initial state) |
| 4 | object index (meaning depends on layer 5, see [terrain.md](terrain.md)) |
| 5 | object type: trees, granite, decorations (see [terrain.md](terrain.md)) |
| 6 | animals |
| 7 | the game's slot for the high byte of the first figure on the node (always 0 in maps; layer 6 is its low byte in the game, the animals in a map) |
| 8 | building quality (precomputed) |
| 9 | owner (always 7 = nobody in maps; see [original_save.md](original_save.md)) |
| 10 | influence (territory strength and border bits; 0 in maps, with a 1 on a few nodes) |
| 11 | resources: bits 5–7 kind (0x20 ground water, 0x40 mountain, 0x80 fish), bits 3–4 the mountain resource (0 coal, 1 iron, 2 gold, 3 granite), bits 0–2 amount; stored values 0x20–0x21, 0x40–0x5F, 0x87. The game uses the layer as it is. |
| 12 | shading, 0..128, 64 = neutral (see [terrain.md](terrain.md)) |
| 13 | regions: the game's land and sea region of each node (e.g. 1 the main land, 0 its water, other numbers further islands and seas, 254 none), precomputed by the editor |

The game loads the 14 layers into the same slots as a saved world (0–12,
and 13 into slot 14: its slot 13 is a scratch layer); see
[original_save.md](original_save.md). Layer meanings marked precomputed will be pinned down when the map
viewer is built (M2).

## Trailer

Either a single `0xFF`, or a list of 5-byte animal records
`u8 species, u16 x, u16 y` terminated by `0xFF`.
