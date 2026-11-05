# Territory — partial

Implemented in `src/sim/territory.cpp`; tests in `tests/test_territory.cpp`.

## Layers

| layer | contents |
|---|---|
| owner | low 3 bits: player 0–6, 7 = nobody |
| influence | bits 0–3: strength left at this node; bits 4–6: border edges towards E, SE, SW; bit 7: node excluded from spreading |

## Building types

The game defines 32 building types of 27 bytes each. Byte 0 is a category
(1 civil, 2 storehouse/harbour/headquarters, 3 military), byte 18 the
territory radius and byte 19 the view radius:

| type | radius | view | |
|---|---|---|---|
| 24 | 10 | 12 | headquarters |
| 25 | 9 | 11 | military (smallest) |
| 26 | 10 | 12 | military |
| 27 | 11 | 13 | military |
| 28 | 12 | 14 | military (largest) |
| 23 | 5 | 6 | (harbour, to be confirmed) |
| 29 | 0 | 20 | lookout tower |

The building records are imported from the player's S2.EXE ([../formats/exe_tables.md](../formats/exe_tables.md)).

## Spreading

A building's node starts with strength = radius. From a node of the
player with strength `s >= 2`, each neighbour that is not excluded (bit 7)
and is unowned, or holds less than `s - 1`, gets owner = player and
strength `s - 1`. Land therefore reaches `radius - 1` steps. When several
buildings claim land, the game applies them in the order they began to
claim it, ring by ring from 1 to the radius: each building record holds a
number from a counter of the game's, given to a headquarters when it is
placed and to a military building when its first soldier arrives, and the
buildings are sorted by it, lowest first. A later claim only takes a node
where it is stronger, so on a tie the land stays with the building that
was manned first.

After a change the game:

1. clears the affected player's land around the building (radius + 2),
2. re-applies every military building within radius + 15, sorted,
3. recomputes the border bits,
4. marks border nodes with the runtime bit 0x80 of the downward terrain
   byte (building quality then refuses them),
5. destroys flags, buildings and road segments that are no longer on
   their owner's land.

Node updates:

- strength: `influence = (influence & 0xF0) | value` (border and exclusion
  bits kept);
- owner: `owner = player | (owner & 0xF8)`;
- taking a node from another player destroys what stands there: a road, a
  flag or a building.

Border edges: for a node's downward triangle (N, E, SE) and upward
triangle (N, SE, SW), when exactly two corners share an owner (not nobody)
and the third corner differs, the edge between the equal corners is an outer
edge of the territory:

| triangle | equal pair | effect |
|---|---|---|
| downward | N, E | bit 0x10 on N (edge N–E), N marked |
| downward | N, SE | bit 0x20 on N (edge N–SE), N marked |
| downward | E, SE | E and SE marked |
| upward | N, SE | bit 0x20 on N, N marked |
| upward | N, SW | bit 0x40 on N (edge N–SW), N and SW marked |
| upward | SE, SW | SW marked |

"Marked" sets the runtime border-node bit 0x80 of the node's downward terrain
byte (building quality refuses such nodes).

Border recompute around a building of radius r: rings 1..r+1 get their
influence rewritten and the border-node bit 0x80 of the downward terrain byte
cleared; rings 1..r+3 then set that bit where three owners meet; rings 1..r+2
get building quality recomputed (node and south-east neighbour).

Each outer edge is drawn with sprite 0 of the owner's nation archive (a
border stone) at its start, middle and end, in the owner's colour. The per-player
sprite table holds each player's nation archive.

*In the port* the stones are placed from the owner layer rather than the
edge bits (which only cover edges whose outside triangle has the pair in two
of the three corner patterns, so edges along the top and bottom of a
territory would get none): a stone on every node that has a neighbour of
another owner, and one halfway to each neighbour of the same owner that is
such a node too, when a triangle beside that edge has a corner of another
owner.

## In the port

`recomputeTerritory()` recomputes everything from a list of sources. Each
start position of a map is a headquarters (radius 10) with its flag on the
south-east node. Flags and roads may only be placed on the player's own land.

After every change of land (a military building occupied or taken, a
colony founded, a building destroyed) what stands on land its player no
longer owns goes: buildings burn, roads crossing such land and flags on it
are removed, with their wares.

*Open:* the building footprint marking around a building's node (nine nodes
from a direction table).

## Fog of war

The owner layer's high bits record what the two human players have seen:
bits 7 and 6 for player 0, bits 5 and 4 for player 1, one bit per triangle
of the node. Computer players see everything.

A node counts as explored when a triangle around it is seen.

What reveals land:
- a building that claims land, around it with its view radius (building
  table byte 19: headquarters 12, barracks 11, guardhouse 12, watchtower 13,
  fortress 14), whenever land is recomputed;
- soldiers and other figures walking off-road, radius 4;
- ships, radius 3 or 6.

Revealing walks rings around the centre, like the work-place search. When
land changes owner where player 0 can see it, player 0 has met that land's
owner: the missions' "contact".

*In the port:*
- One bit per node and human player.
- Rings reveal whole nodes; the original reveals triangle by triangle, so
  the edges may differ.
- Attacking and fighting soldiers reveal radius 4 every 8 steps.
- Contact is "player 0 has seen land of that player".
- Unseen nodes are drawn black, on the map and the minimap.


## Scouts

The flag window's "send scouts" (text 507, IO.DAT 96) sends a scout (job 27;
or a helper with the job's tool) from the nearest storehouse to the flag
along the roads. From there the game's search (kind 4: radius 15, the first
3 nodes the player has not seen, one at random) gives him a place, which he
walks to off-road; every step he sees 4 nodes around him. At each place he
looks again from the flag; with nothing unseen left in reach he walks back to
the flag and home. *In the port* he waits 20 steps at each place (the
look-around animation is not decoded); computer players see everything, so
their scouts come straight back.
