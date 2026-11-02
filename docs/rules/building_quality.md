# Building quality — verified

Computed per node; stored in the quality layer (map layer 8). Reproduces the
stored layer of all 179 shipped maps exactly (`tests/test_build_quality.cpp`).

## Layer byte

| bits | meaning |
|---|---|
| 0–2 | quality: 0 nothing, 1 flag, 2 hut, 3 house, 4 castle, 5 mine |
| 3 (0x08) | set unless the node is plain land with no obstacles around |
| 4 (0x10) | node impassable: stays set only on the early exits (unbuildable terrain, granite, fields, blocking decorations) |
| 5 (0x20) | set when no flag may be placed on the node |
| 6 (0x40) | no new road may pass the node; cleared only when the node has no road and no blocking object |
| 7 (0x80) | preserved; when set the node gets nothing |

Typical stored values: 1, 2, 4 (plain land), 9, 10, 12, 13 (with 0x08),
0x68 (blocked by an object), 0x78 (unbuildable terrain).

## Directions and neighbourhoods

Directions 0..5 = E, SE, SW, W, NW, NE. Odd rows are shifted half a node right.

The six triangles around a node: the upward triangle of the NE neighbour, the
node's downward and upward triangles, the downward triangle of the W neighbour,
the upward and downward triangles of the NW neighbour.

## Terrain mask

Every triangle's terrain group (see [../formats/terrain.md](../formats/terrain.md))
contributes an "any" bit (OR over the six) and "all" bits (AND over the six):

| group | any | all |
|---|---|---|
| 0 meadow, 1 savannah, 10 steppe | land 0x8000 | buildable 0x4000, plain land 0x100000 |
| 8 mountain meadow / buildable water | land 0x8000 | buildable 0x4000 |
| 2, 3 mountain | mountain 0x200 | mountain 0x100 |
| 4 snow | snow 0x800 | snow 0x400 |
| 5 swamp | swamp 0x20 | swamp 0x10 |
| 6 desert 1 | desert 0x2000 | desert 0x1000 |
| 9 desert 2 | desert2 0x20000 | desert2 0x10000 |
| 7 water | water 0x80 | water 0x40 |
| 11 lava | lava 0x80000 | lava 0x40000 |
| 13 water (no ships) | 0x200000 | — |
| 12 none | — | — |

## Algorithm

1. Start with `status = (old & 0x80) | 0x78`, store it.
2. Stop (keep 0x78) if the mask has any lava, any snow, all water or all swamp;
   or only water and swamp (`mask & ~0xA0 == 0` with both 0x80 and 0x20 set);
   or any no-ship water.
3. Object on the node:
   - tree → store `status & 0xEF` (0x68), stop;
   - blocking decoration, granite, field → stop;
   - flag or building (object class 0x80..0xBF) → store 0x68, stop;
   - classes 0xDC, 0xE4, 0x40..0x7F, or status bit 0x80 → stop;
   - downward terrain byte has bit 0x80 → store 0x68, stop.
4. Scan the six neighbours (NE, E, SE, SW, W, NW): note a flag/building, an
   obstacle (class 0x40..0x7F, granite, field, class 0xDC), a tree, and on SE
   the terrain bit 0x80.
5. No flag/building among the neighbours → quality = flag, clear bit 0x20.
6. `bits = status & 0xEF`. If the node has a road, the result is `bits | quality`
   (at most a flag). Otherwise clear 0x40, and clear 0x08 if the mask has plain
   land and no obstacle is around. Then a building is possible only if SE has
   no terrain bit 0x80, SE may take a flag (it holds a flag/building, or its
   stored bit 0x20 is clear), and there is no obstacle around:
   - all mountain: mine if `alt(SE) < alt + 4`;
   - all buildable: if `alt(SE) < alt + 2` and the largest altitude difference
     to the six neighbours is ≤ 3:
     - a tree next to the node → hut;
     - else castle, lowered by the 12 nodes at distance 2 (walk from two steps NW,
       two steps each E, SE, SW, W, NW, NE): an object of class 0x40..0x7F →
       house; an altitude difference > 2 → hut (and stop);
     - still castle: walking W, then NE, then E from the node (the W, NW and NE
       neighbours), a road or flag/building there → house.
7. Store `bits | quality`.

Altitudes use the low 7 bits. Because step 6 reads the stored bit 0x20 of the
SE neighbour, recomputing a whole map goes row by row from the top, as the
stored layers were produced.

## Map loading

- Object type 0x80 in map files marks a player's headquarters (index = player);
  it is not an object and is removed before computing (the game places the HQ
  building there at start).
- Bit 0x80 of terrain bytes is a runtime flag; one shipped map (`OMAP02.WLD`)
  contains stray copies, which are cleared on load.
