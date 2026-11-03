# Workers and production

## Workers

A finished civil building (category 1) with a worker job (building type
byte 3) gets that worker from the storehouse. The worker walks there along
the roads and enters the building.

## Building state

Besides the wait counter, a civil building keeps up to 4 output slots
(type byte 6) holding finished products, its input stock, and flags:
worker at home, waiting between cycles, has output, and production stopped.

## Production period

Every 48 steps (at step counter + 2 ≡ 0 mod 48) each occupied civil building
is updated:

- **Waiting between cycles:** the wait counter goes up by one. When it
  reaches the type's byte 7 (woodcutter 14, forester 7, quarry 14,
  fisher 17, sawmill 5, ...), the cycle ends, but only if the worker is at
  home; otherwise the counter is held.
- **Has output, worker at home:** the first product is carried out to the
  flag. This comes before everything else, so full output slots hold up
  production.
- **Idle, worker at home:** the building looks for work, by type:
  - woodcutter 0, forester 1, quarry 2, fisher 3 and hunter 4 search for a
    place outside;
  - farm 6 has its own rule;
  - the mines 18–21 have their own rule (food and resources);
  - the well 30, the catapult 31 and the shipyard 16 have their own rules
    (if the shipyard's rule does not start work, the general rule applies);
  - every other type follows the general rule: if each input (bytes 8–11)
    has at least one in store, one of each is used up and the cycle starts.

## End of a cycle

- Types 0–4 and 6 do nothing: their worker brings the product.
- Metalworks 13: a tool (wares 16–27), picked at random with weights from
  the player's tool settings.
- Armory 14: shield (29) and sword (28) in turn.
- Shipyard 16: a boat (30), unless it is set to build ships.
- Donkey breeder 8: a donkey (job 29) goes to a road that needs one, or to
  the storehouse.
- Everything else: its product (byte 4).

The product goes into the first free output slot.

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

Workshops follow the rules above: storehouses send their inputs up to the
amounts in bytes 12–15, one ware per building and dispatch round. The
sawmill, mill, bakery, brewery, smelter, mint, metalworks, armory,
slaughterhouse, pig farm, shipyard (boats) and well all produce this way.
Woodcutter and forester work as above:

- The woodcutter fells the tree and the tree falls through its 4 falling
  sprites. He carries the wood home (drawn with the ware's figure from
  `CARRIER.BOB`) and the wood goes onto the flag, addressed to the
  storehouse.
- The forester plants a seedling of species 0, 1, 2, 6, 7 or 8, picked at
  random.

*Approximations:*
- Products are put on the flag directly; the original has the worker carry
  each one out.
- The metalworks' tool weights are all equal.
- Work times (felling 64 steps, falling 4 × 6 steps, planting 48 steps).
- The planted species per landscape.
- The same-region check, which is replaced by the path search.

Byte 3 of the job figure table (see [figures.md](figures.md)) is not
understood yet.

Still to do: quarry (granite), fisher, hunter, farms and fields (the world
sweep also ripens fields), mines (food and resources), donkey breeding, and
the well's own rule.
