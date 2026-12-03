# Flags and roads — partial

Implemented in `src/sim/roads.cpp`; tests in `tests/test_roads.cpp`.

## Road layer

One byte per node:

| bits | meaning |
|---|---|
| 0–1 | road type of the segment going east |
| 2–3 | … south-east |
| 4–5 | … south-west |
| 6–7 | a road touches this node (drawn as a small patch on the node) |

Each segment is stored once, at its west/north end; segments going W, NW or
NE are found at the neighbour in that direction.

Writing a road (start flag → nodes → end flag), for each step:

1. mark the current node: bits 6–7 = road type; clear bit 0x40 of its
   downward terrain byte and set it again if any of the six triangles around
   it is mountain (the renderer then uses the mountain road strip);
2. E/SE/SW: set the segment bits at the current node; W/NW/NE: move first and
   set the opposite direction's bits at the new node;
3. mark the new node the same way;
4. recompute building quality of the new node and its six neighbours (order:
   node, NW, NE, E, SE, SW, W). Road types: 1 normal, 2
second type (upgraded road), 3 sea route (drawn unlit). The type is also
byte 1 of the road record. The shipped maps
contain no roads. Building quality treats any non-zero byte as "road here".

## Quality-layer status bits used by roads

| bit | meaning |
|---|---|
| 0x10 | node impassable (left set by building quality's early exits: water, lava, snow, granite, fields, blocking decorations) |
| 0x20 | no flag may be placed on the node |
| 0x40 | no new road may pass: a road is on the node, or an object (tree, flag, building, granite, field, a decoration that blocks building) is there; other decorations stay under the road |

## Flags

A flag may be placed where bit 0x20 is clear. Two flags can never be
neighbours; buildings may be next to flags. A finished road ending on a node
without a flag gets one there if allowed.

## Terrain steps

Indexing the six triangles around a node as in [building_quality.md](building_quality.md),
the edge in direction `d` lies between triangles `d` and `(d+1) % 6`:

- land step: possible if either flanking triangle is walkable;
- sea step: possible if both flanking triangles are ship water;
- a node is reachable on land if any of its six triangles is walkable.

Walkable groups: meadow, savannah, steppe, mountains, deserts, mountain meadow
(not snow, swamp, water, lava). Ship water: group 7 only (not "water, no
ships").

## Building a road

The builder keeps the route as a list of node positions (at most 100). While
building, a temporary road is rebuilt from the list after every step so it is
drawn; finishing replaces it with the final road (all nodes but the cursor).

1. **Route search** (when the player points at a target): breadth-first search
   from the start flag over at most 20 steps; each frontier is capped at 1000
   nodes. Land roads expand through nodes that are passable (0x10 clear) and
   have no road (0x40 clear, road byte 0); sea routes through nodes holding a
   flag or building, or surrounded by water without a road. The target itself
   ends the search. Among equally short routes the original picks randomly.
2. **Following the route** one step at a time, each step is checked:
   - sea route: sea step possible, fewer than 4 nodes in the route so far, and the next
     node holds a flag, or has no road, belongs to the player and its downward
     terrain has no runtime bit 0x80;
   - land road: the next node has walkable terrain or the land step is
     possible; in mode 2 also an altitude change of at most 1 and no sharp turn
     back next to the previous direction; a node that already has a road may
     only be entered at a flag/building (in mode 1 always, otherwise only at
     objects of kind 2 or 3 and with more than 2 nodes in the route).
   - stepping back along the last segment removes it;
   - a road holds at most 100 nodes.
3. Reaching one of the player's own flags finishes the road; another player's
   flag cancels the step. If the route ends on a free node where a flag is
   allowed, a flag is placed and the road ends there.

## Road network records

| record | layout |
|---|---|
| road (18 bytes, at most 8000) | +0 in use, +1 type, +4 carrier, +6 start flag, +8 end flag (0xFFFE = open, while building), +10 number of intermediate nodes, +12 node list (x, y words) |
| flag | +2 x, +4 y, +6 neighbouring flag per direction (6 words, 0xFFFF none), +0x12 road per direction (6 words) |

Creating a road from a node list: fail if both ends are the same flag (1),
no free road record (2), or either flag already has a road in the direction
of the road's first/last node (3, 4). Otherwise link both flags' direction
slots (neighbour flag + road), request a carrier (a boat carrier for sea
routes), write the road layer as above, and clear removable decorations on
every node of the road.

*In the port:* the carrier is a helper from the nearest storehouse; a sea
route's carrier also takes a boat (ware 30) from that storehouse. A road
that could not get one (no helper, or no boat) asks again in every 16-step
dispatch until one comes. Boat carriers are drawn like other carriers.

**Flags on roads.** A flag placed on a node of a road splits it into two
roads joined at the new flag; the carrier keeps the part it is on, the
other part gets one of its own. A road being built may also end on a node
of another road (if a flag is allowed there): a flag is placed, splitting
that road, and the new road ends at it. Clicking a node further away lays
the shortest route there (at most 20 steps), as the game does; reaching one
of the player's flags finishes the road.

*In the port* a click on a flag's picture (which stands above its node)
while a road is being built counts as a click on the flag; the game itself
takes the node nearest to the pointer.

**While building**, the road so far is drawn like a finished road (the game
writes it as a temporary road). Around its end the game shows, on each
neighbour the road can step to, a slope marker by the altitude change (map
sprites 60 flat; 61, 62, 63 up by 1, 2, 3 or more; 64, 65, 66 down), on the
node it came from the "back" arrow (67), on a flag of the player it can end
at the slope halfway and a flag marker (20) on the flag, and on the end
itself sprite 21. The building-site icons (the menu bar's construction aid) may stay
on meanwhile; they do not change what a click does. While the player is still building, an open road
(end 0xFFFE) linked only at the start flag is used for drawing.

## Removing a road

1. For a finished road, every intermediate node and both end flags (and the
   node north-west of each) are processed for figures/wares on them (*open*,
   part of the economy).
2. The road's carrier is released (a boat carrier's boat first).
3. Both flags' direction slots for the road are cleared.
4. The road layer is rewritten along the road with type 0 by the same writer
   (segments and node marks cleared, mountain bit recomputed, building quality
   updated around every node), and the record is freed. Records are reused
   lowest index first.

*Open:* the meaning of mode 2 and of object kinds 2/3, the random choice
between equal routes (needs the deterministic PRNG).

## Drawing

Roads are drawn after the terrain, from each node's road byte:

| segment | quad corners (node n, target t) |
|---|---|
| east | (n.x−3, n.y+3) (n.x−3, n.y−3) (t.x+3, t.y−3) (t.x+3, t.y+3) |
| south-east | (n.x−5, n.y) (n.x, n.y−5) (t.x+5, t.y) (t.x, t.y+5) |
| south-west | (n.x, n.y−5) (n.x+5, n.y) (t.x, t.y+5) (t.x−5, t.y) |
| node patch (bits 6–7) | the square n ± 3 |

Texture: u 192.5 to 239.5 along the segment (patch: 240.5 to 254.5), v from
the top of the road strip row `16 · (type − 1)` (row 160 if the node's
mountain-road bit is set) over 15 pixels; corners take the light of their
node, sea routes (type 3) are unlit.

## Flags

Flag sprites come from the owner's nation archive (`MBOB/<NATION>_Z.LST`, in
winter `W<NATION>_Z.LST`; nations in the order Roman, Viking, Japanese,
African): sprites 100–107 (flag record type 2: 120–127, type 3: 140–147),
shadows 10 slots later, drawn in the player's colour (`0x80 + 4 · player`).
Frame = `((flag id & 7) + animation counter) & 7`. Wares waiting at a flag are
drawn at eight fixed slot offsets around it.

Building-site markers for the viewing player's land use map sprites 50 (flag),
51 (hut), 52 (house), 53 (castle; 55 if the upward terrain byte has bit 0x40,
a harbour site) and 54 (mine).

## Laying out a road

A player lays out a road from one of their flags, segment by segment. Each
click adds the route (the search above, at most 20 steps) from the current
end to the clicked node; a click on the node before the end (where the
game shows its red step-back arrow) takes the last step back. The
road is built when it reaches another flag. Clicking the current end again
opens the activity window's road-building buttons (36×36 in its top row):
erect a flag there (io052, 243; only where a flag may stand), a landing
flag next to water (io076, 245) and stop building the road (io092, 259).
A landing flag is a flag like any other: the game offers it (in the
activity window's flag tab too) instead of the plain flag where there is
water next to the node, that is where two neighbouring triangles around it
are both water. A flag with water next to it also offers a **water way**
(io077, 248) besides the road: it is laid out the same way over open water
nodes without a road and is carried by a helper with a boat (ware 30).
*In the port* Backspace also takes back the last segment.

- A road holds at most 100 nodes and may not cross itself.
- Every node must be on the player's land.

When the road is built, every intermediate node is checked again
(passable, no road, no flag or building).

In the port this is `RoadPlan` (`src/sim/road_plan.h`), which the user
interface keeps while the road is laid out. The road is then built with a
`BuildRoad` command carrying the steps.

