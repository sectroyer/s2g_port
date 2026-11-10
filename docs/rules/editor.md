# The map editor's rules

What the game's map editor computes itself, and how its tools change a map.
The port's `EditMap` (src/editor) follows these rules; recomputing the
building quality, regions (with the header's area records), resources and
shading of all 179 shipped maps gives them back byte for byte.

## Node classes

Each node's six triangles (in the game's order: up NE, down node, up node,
down W, up NW, down NW) are classified by their terrain groups into "any" and
"all" bits (the same classes the game uses, `terrain_mask` in
sim/build_quality.h): some or every triangle water, swamp, mountain, snow,
desert, lava, buildable land, plain land, water without ships.

A settler may walk along an edge when either triangle beside it is walkable:
every group except water, "none" and water without ships.

## Before saving

In this order:

1. Trees on nodes that are all water, all swamp, all snow or all lava are
   removed.
2. Building quality, over the whole map, row by row, twice (each node reads
   its south-east neighbour's quality as it is at that moment).
3. Regions and area records.
4. Resources.

The header byte at offset 84 records whether the world test (below) failed
(1) or passed (0). The nations are not written (0).

### Building quality

Per node, starting from the stored value's bit 0x80:

- the value becomes 0x78 | (old & 0x80) ("nothing"); the harbour mark
  (bit 0x40 of the upward triangle) is cleared, and the resource byte keeps
  only a mountain's kind and amount (others become 0);
- nothing on any lava or snow, all water or swamp, only water and swamp, or
  any water without ships;
- a tree: 0x68; a blocking decoration, granite, or object class 0xE4, or bit
  0x80 set: nothing;
- the six neighbours are looked at: granite, trees, and whether the
  south-east one's downward triangle has bit 0x80;
- the status bits become 0x08 (0 on plain land without granite next to it);
- a flag only (1): granite next to it, the south-east neighbour blocked or
  without a flag (bit 0x20 of its quality), not all buildable land, the
  south-east neighbour at least 2 higher, or a neighbour more than 3 higher
  or lower;
- all mountain: a mine (5) if the south-east neighbour is less than 4
  higher, else a flag;
- a tree next to it: a hut (2);
- otherwise a castle (4), a house (3) if a node two steps away holds an
  object of class 0x40, and a hut (2) as soon as a node two steps away is
  more than 2 higher or lower.

This editor never marks harbours.

### Regions

Every node's region starts at 255, and the area records' kinds at 0. Row by
row, each node without a region starts a new one: all water makes a water
region (kind 2), any or all meadow, mountain or desert a land region (kind
1); anything else gets 254 and no region. A water region spreads to
neighbours that are all water; a land region to neighbours of those land
classes that can be walked to. The region's number is its record's index:
{kind, the first node's x and y, the node count}. Records after the last
keep their other fields.

### Resources

Two passes; only the second's result counts.

- All mountain: the user's resource kind and amount are kept (0x40 | kind |
  amount).
- All buildable land: ground water, 0x21 if the three rings around (36
  nodes) score more than 24 (+1 for buildable land, +10 for water or swamp),
  else 0x20.
- All water: fish (0x87) if a neighbour is neither all water nor water
  without ships, else 0.
- Anything else: 0.

So fish and ground water are always computed; only the mountains' resources
come from the user.

### Shading

With h the altitude (0..127) of a node and its neighbours W, W of W, W of SW
and NE: s = 2·h(W) + h(WW) + 3·h(SW−W) − 3·h(NE) − 3·h(node), and the shading
is 64 − 3·s, clamped to 0..128. Computed when a map is loaded and after each
height change.
