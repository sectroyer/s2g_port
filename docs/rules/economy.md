# Wares and construction

## Wares

A ware is either lying at a flag or being carried. Each flag has 8 slots;
the wares lying there are drawn around the flag at these offsets (slot 0..7):

| slot | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| x | 2 | -2 | 5 | -5 | 8 | -8 | 11 | -11 |
| y (up) | 5 | 5 | 4 | 4 | 3 | 3 | 0 | 0 |

The game's ware table (5 bytes per ware) gives each ware a graphic number at
+0 (u16). The ware on the ground is map archive sprite `2200 + graphic`, and
a carrier with the ware is `CARRIER.BOB` block `graphic`.

| ware | graphic | ware | graphic | ware | graphic |
|---|---|---|---|---|---|
| 0 wood | 22 | 11 coal | 31 | 22 crucible | 7 |
| 1 boards | 23 | 12 iron ore | 30 | 23 rod and line | 8 |
| 2 stones | 24 | 13 gold | 29 | 24 scythe | 9 |
| 3 pigs | 33 | 14 iron | 17 | 25 cleaver | 12 |
| 4 grain | 27 | 15 coins | 28 | 26 rolling pin | 13 |
| 5 flour | 18 | 16 tongs | 1 | 27 bow | 14 |
| 6 fish | 19 | 17 axe | 3 | 28 sword | 16 |
| 7 meat | 32 | 18 saw | 4 | 29 shield | 21 |
| 8 bread | 20 | 19 pick-axe | 5 | 30 boat | 15 |
| 9 water | 11 | 20 hammer | 2 | | |
| 10 beer | 0 | 21 shovel | 6 | | |

Byte +2 is the graphic + 50 and byte +4 a ware group (0..13); their use is
not known yet.

## Routing

Every ware at a flag knows the road it leaves by next. The game finds it
with a cheapest-first search over flags, up to a total cost of 250. With
the options used for wares, going along a road into a flag costs:

- the road's node count + 1;
- **+10** if the road has no carrier yet (road byte +1 bit 4 is clear);
  otherwise **+ the road's load** (byte +3);
- **+ (n − 3)** if the flag entered holds n > 4 wares.

The road's load changes in the carrier's idle check every 3 steps: +1
(at most 255) when the carrier finds a ware waiting for its road, −10
(at least 0) when it does not. A further option allows sea routes.

The port recomputes the next road at every flag, and again for wares
whose way was lost when a road was removed.

## Storehouses

The headquarters (24), storehouses (22) and harbours (23), building
category 2, hold stock once finished. Wherever the game needs a storehouse,
it takes the one that is cheapest to reach by road (the routing costs
above, within 250) and that has what is needed:

- the carrier for a new road;
- builders, workers and donkeys;
- requested wares;
- the place products are sent to and workers return to.

A storehouse needs no worker. A new one starts empty.

*In the port:* all of the above. The original also lets wares and workers
go to a building that requests them directly, instead of to a storehouse;
that is not done yet.

## Busy roads and donkeys

Road record byte +1 holds a 2-bit state (1 normal road, 2 donkey road) and
+0x10 a traffic counter. +2 is the carrier and +4 the donkey.

- Every time a carrier picks up a ware on a normal road with no donkey,
  the counter goes up. At 100 the road becomes a donkey road: the road
  layer is rewritten with type 2 (drawn wider), flags of type 1 at both
  ends become type 2 (flag sprites 120+), and a donkey (job 29) is
  requested for it.
- Every 500 steps (step counter + 1 ≡ 0 mod 500) the counter of every
  normal road goes down by one.
- A donkey is a second carrier with the same rules.
- Drawing: a donkey is map archive sprite `2000 + 8 * dir + frame`, its
  shadow 2048, 2049, 2050 (directions 0–2, repeated for 3–5). A carried
  ware is map sprite `2350 + graphic`, offset per direction and frame by
  two 48-entry tables (x − 140, y − 80).

*In the port:* all of the above. Donkeys come from the storehouse's stock
when a dispatch round finds a donkey road without one. The original also
counts figures walking along a road.

## Ware requests (the original's timing)

- **Every 240 steps:** each occupied workshop asks for at most one input
  ware. It picks the input with the lowest (in store + on the way) that is
  below its capacity. It asks right away if that input has nothing at all;
  otherwise only when no ware is on the way to the building.
- **Every 80 steps:** the queue of ware requests is served by a storehouse
  that has the ware.

*In the port:* workshop inputs follow both rules. Steps where the counter
is 0 mod 240 run the request round, and steps where it plus 3 is 0 mod 80
serve the queue. "Occupied" is taken as the worker being at home or on its
way. Construction materials and builders still use the port's 8-step
dispatch; their original rule is not matched yet.

## Construction

A construction site needs a builder (job 19) and its materials. The building
type table has byte 16 for boards (ware 1) and byte 17 for stones (ware 2).

- **New site:** it requests a builder.
- **Job-request round (every 16 steps):** a site's builder request is served
  by a storehouse with a builder. In the port, a helper with a hammer
  becomes one if there is none. As soon as the builder is assigned, all
  of the site's materials are requested at once; the 80-step request
  queue then serves them.
- **Building round (every 48 steps, with the builder on the site):**
  - The site keeps a counter. After a material is built in, the counter
    runs from 1 to 9, which takes 8 rounds.
  - Then the next material is built in: boards first, then stones. If it
    has not arrived, the counter is set to 0xFF and the site checks every
    round.
  - One material therefore takes 9 × 48 = 432 steps; a woodcutter's hut
    (2 boards) takes about 900 steps once the builder is there.
- **Finished:** when every material is built in, the site is finished, the
  builder walks home, and a building with a worker job requests its
  worker.
- **Drawing:** the site marker (nation sprite 455) until the first material
  is in. Then the skeleton (building sprite + 2) rises over the first half
  of the materials and the building over the second half, smoothed by the
  counter.

*Approximation:* how the skeleton and building are cut, and the
storehouse's search range (the game looks within 250 for a storehouse
with a builder).
