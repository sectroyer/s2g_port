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
NE are found at the neighbour in that direction. Road types: 1 normal, 2
second type (upgraded road), 3 sea route (drawn unlit). The shipped maps
contain no roads. Building quality treats any non-zero byte as "road here".

## Quality-layer status bits used by roads

| bit | meaning |
|---|---|
| 0x10 | node impassable (left set by building quality's early exits: water, lava, snow, granite, fields, blocking decorations) |
| 0x20 | no flag may be placed on the node |
| 0x40 | a road is on the node |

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

*Open:* the meaning of mode 2 and of object kinds 2/3, the random choice
between equal routes (needs the deterministic PRNG), and what happens after a
road is finished (carrier assignment, a per-player update).
