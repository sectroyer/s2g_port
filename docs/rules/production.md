# Workers and production

## Workers

A finished civil building (category 1) with a worker job (building type
byte 3) gets that worker from the storehouse. The worker walks there along
the roads and enters the building.

## Production period

Every 48 steps (at step counter + 2 ≡ 0 mod 48) each occupied civil building
is updated:

- **Waiting between cycles:** the wait counter goes up by one. When it
  reaches the type's byte 7 (woodcutter 14, forester 7, quarry 14,
  fisher 17, sawmill 5, ...), the cycle ends, but only if the worker is at
  home; otherwise the counter is held.
- **Idle, worker at home:** the building looks for work. Workers who work
  outside (woodcutter, forester, quarry, fisher, hunter, ...) search for a
  place; workshops check their inputs.

When work is found, the worker leaves, the building starts waiting and the
counter starts at 0. The wait and the trip run at the same time, so a cycle
lasts at least byte 7 × 48 steps (woodcutter: 672 steps, about 84 seconds).

## Searching for a work place

Outside workers search in rings around the building, using a table of
search kinds (10 bytes each: test function, centre flag, radius, maximum
number of candidates, same-region flag):

| kind | used by | radius | candidates |
|---|---|---|---|
| 5 | woodcutter | 6 | 5 |
| 6 | forester | 6 | 8 |
| 0 | — | 8 | 3 |
| 3 | — | 12 | 20 |
| 4 | — | 15 | 3 |
| 10 | — | 12 | 5 |

Ring i (1..radius) starts one step north-west of the previous ring's start
and walks i steps each to the east, south-east, south-west, west,
north-west and north-east. Every node that passes the test is a candidate;
the search stops when the maximum is reached. One candidate is chosen at
random.

- **Woodcutter test:** a grown tree (type 0xC4–0xC7, stage 3, not falling)
  of a species that can be felled. The tree-species table (4 bytes per
  species) has byte 0 = can be felled: every species except 5.
- **Forester test:** building-quality bit 0x08 clear (plain land with no
  obstacles around). The port also requires an empty node of the player's
  land.

The worker leaves through the building's flag and walks off-road to the
place. That path is found with the same breadth-first search as roads, at
most 60 steps, over nodes whose quality bit 0x10 is clear.

## Trees

The world sweep runs every step and handles one map row per two calls; the
row counter runs 0..255, and rows past the map height are skipped. A tree
that is not grown and not falling (index bit 0x08) grows one stage (index
+ 0x10). So a tree grows one stage every 512 steps, from seedling to grown
in 1536 steps (about 3 minutes).

## In the port

Woodcutter and forester work as above:

- The woodcutter fells the tree and the tree falls through its 4 falling
  sprites. He carries the wood home (drawn with the ware's figure from
  `CARRIER.BOB`) and the wood goes onto the flag, addressed to the
  storehouse.
- The forester plants a seedling of species 0, 1, 2, 6, 7 or 8, picked at
  random.

*Approximations:*
- Work times (felling 64 steps, falling 4 × 6 steps, planting 48 steps).
- The planted species per landscape.
- The same-region check, which is replaced by the path search.

Byte 3 of the job figure table (see [figures.md](figures.md)) is not
understood yet.

Still to do: quarry (granite), fisher, hunter, the workshops (inputs,
then the wait, then the product), farms and fields (the world sweep also
ripens fields).
