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

The full table is in `src/sim/building_types.cpp`.

## Spreading

A building's node starts with strength = radius. From a node of the
player with strength `s >= 2`, each neighbour that is not excluded (bit 7)
and is unowned, or holds less than `s - 1`, gets owner = player and
strength `s - 1`. Land therefore reaches `radius - 1` steps. When several
buildings claim land, the game applies them in the order of a building
field (sorted), ring by ring from 1 to the radius.

After a change the game:

1. clears the affected player's land around the building (radius + 2),
2. re-applies every military building within radius + 15, sorted,
3. recomputes the border bits,
4. marks border nodes with the runtime bit 0x80 of the downward terrain
   byte (building quality then refuses them),
5. destroys flags, buildings and road segments that are no longer on
   their owner's land.

Border edges are drawn with three markers each in the owner's colour.

## In the port

`recomputeTerritory()` recomputes everything from a list of sources. Each
start position of a map is a headquarters (radius 10) with its flag on the
south-east node. Flags and roads may only be placed on the player's own land.

*Open:* the exact clearing and centre helpers, the per-node re-marking when
land is taken from another player, the border-node runtime bit, the building
field used for sorting, and the exact border marker drawing.
