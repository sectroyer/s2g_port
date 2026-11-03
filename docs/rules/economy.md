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

Every ware at a flag knows the road it leaves by next. In the port this is
the first road of the shortest way to the destination's flag, counting road
length in nodes. It is chosen again at every flag. Wares without a way
(after a road was removed) try again at the next dispatch round.

*Approximation:* the original's route search (with its cost for roads that
are busy or have donkeys) has not been matched yet.

## Construction

A construction site needs a builder (job 19) and its materials. The building
type table has byte 16 for boards (ware 1) and byte 17 for stones (ware 2).

In the port:

- The headquarters looks for sites to supply every 8 steps. For each site it
  can reach by road, it sends a builder if none is assigned and orders one
  more material per round, putting the ware on its flag.
- The builder walks to the site's flag and into the site. For each material
  that has arrived it works 64 steps and then builds it in.
- When all materials are built in, the building is finished and the builder
  walks back to the headquarters.
- Drawing: the site marker (nation sprite 455) until work starts. Then the
  skeleton (building sprite + 2) rises with the first half of the work and
  the building itself with the second half.

*Approximations:* the dispatch period, the order in which storehouses serve
sites, the work time per material and how the skeleton and building are cut
are placeholders until they are matched with the original.
