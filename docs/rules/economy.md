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

Byte +2 is the graphic + 50 (its use is not known yet). Byte +4 is the
ware's transport group (see "Settings" below).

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

*In the port:* all of the above. Products go directly to a building that
wants them (see "Where products go"); workers still come from storehouses
only.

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

- A settler walking along the roads (to work, to a building site, home)
  counts too, for each road it steps onto.

*In the port:* all of the above. Donkeys come from the storehouse's stock
when a dispatch round finds a donkey road without one.

## Ware requests (the original's timing)

- **Every 240 steps:** each occupied workshop asks for at most one input
  ware. It picks the input with the lowest (in store + on the way) that is
  below its capacity. It asks right away if that input has nothing at all;
  otherwise only when no ware is on the way to the building.
- **A request's priority** (0..100) starts at the player's weight of the
  building type for the ware, or the construction weight for a site. A
  military building's (coins) is 40 × its zone instead, or 100 when that
  and the weight together pass 100.
- **Every 16 steps:** each waiting request gains 1 priority (at most 100).
  The 20 highest are chosen: the first 20 fill 20 places, and each later
  one higher than the lowest (of equals, the first) takes that one's
  place; they are tried in the order of the places, each by the cheapest
  storehouse to reach within 250 that has the ware. A ware request that
  cannot be served loses 40 (at least 0), so others get their turn; a
  request for a person (a road's carrier too) is tried at priority 40 and
  is left at 0 when nobody can be sent.
- Every request (wares and people) is served only from a storehouse within
  a road cost of 250.
- **People are requested in the same table:** a building without its
  worker asks for one (priority 50); the request competes with the ware
  requests for the 20 places. It is served by the cheapest storehouse to
  reach that has the worker, or a helper and the job's tool.
- A new request takes the lowest free place in the table, so of equal
  priorities the one in the lower place is tried first. The game keeps a
  request for a person in its place (as served) until he arrives. *In the
  port* a served request frees its place at once: keeping it until the
  next round after his arrival put the computer players further from the
  original's saves.
- **Roads ask the same way** for a helper to carry (and a donkey road for a
  donkey), priority 70.
- **Sites ask the same way** for their builder, priority 50 (once per
  site; a site's saved request keeps its slot).
- **Every 80 steps** (step + 3 ≡ 0 mod 80) the game finds a destination for
  every ware that has none (see "Where products go" below).

*In the port:* workshop inputs follow the request rules. Steps where the
counter is 0 mod 240 run the input round; requests are served with the
16-step dispatch. A building asks whether its worker is there or not (as
the game does); an exhausted mine does not ask. A site's materials are requested all at once when its builder is
assigned (see "Construction") and are served the same way.

## Settings

Each player has a 1116-byte block of economy settings:

| offset | size | contents |
|---|---|---|
| 0 | 32 × 31 | weight of each building type for each ware (0..100) |
| 992 | 31 | weight of construction sites for each ware (100) |
| 1023 | 12 | the tool weights (wares 16..27) |
| 1036 | 6 × 6 | the distribution window's sliders |
| 1071 | 14 | rank of each transport group (0 first) |
| 1085 | | military settings |

At the start every building type's weight is its default for all wares:

| type | 5 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 | 20 | 21 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| weight | 70 | 30 | 20 | 50 | 50 | 60 | 70 | 40 | 80 | 100 | 20 | 30 | 100 | 70 | 50 | 30 |

(types 22..31: 10, 40, 10, 40, 50, 60, 70, 40, 10, 80; the others 0). The
sliders start at the weights they stand for.

**Distribution.** Six groups, each a ware and up to five buildings; a slider
sets the weight of its building for the group's ware (the food slider sets
fish, bread and meat at once):

| group | ware | buildings |
|---|---|---|
| food | meat (with fish, bread) | granite, coal, iron and gold mine (21, 20, 19, 18) |
| grain | 4 | mill 10, pig farm 7, donkey breeder 8, brewery 17 |
| iron | 14 | armory 14, metalworks 13 |
| coal | 11 | armory 14, iron smelter 12, mint 15 |
| boards | 1 | construction sites, metalworks 13, shipyard 16 |
| water | 9 | bakery 11, brewery 17, donkey breeder 8, pig farm 7 |

**Transport.** The wares fall into 14 groups: 0 wood, 1 boards, 2 stones,
3 food (pigs, grain, flour, fish, meat, bread), 4 water, 5 beer, 6 coal,
7 iron ore, 8 gold, 9 iron, 10 coins, 11 tools, 12 weapons, 13 boats. Each
group has a rank; giving a group a rank swaps it with the group that had
it. Default ranks per group: 9, 7, 8, 11, 10, 2, 6, 5, 4, 3, 0, 12, 1, 13
(coins first, then weapons, beer, gold, iron). A storehouse sending its
wares out goes by this order. *In the port* a carrier also takes the first
in this order when several wares wait at a flag for its road.

**Tools.** Default weights tongs 10, axe 40, saw 20, pick-axe 50, hammer 70,
shovel 10, crucible 30, rod 10, scythe 20, cleaver 10, rolling pin 20,
bow 10. Every 480 steps a computer player sets its tool weights from the
tools its waiting buildings lack.

## Where products go

The game sends a new ware to the building that wants it most. It searches
outwards over the roads (cost up to 245) and looks at the first 10
buildings that want the ware; a building's want, less a tenth of the cost
to reach it (at least 1), decides:

- a construction site with its builder there that still needs the ware:
  the construction weight;
- a finished, working building with the ware as an input that is not
  full: (3 × weight + 100 − filled %) / 4; a military building adds
  40 × its zone (inland 0, centre 1, border 2; at most 100), and wants
  nothing when its lowest rank inside is the general's; a building whose
  production is stopped wants nothing;
- a storehouse that takes the ware: 5 (60 for boards and stones at a
  harbour gathering an expedition); for beer, swords and shields 5 more for
  each piece it is short of the mean of the other two in that storehouse
  (at most 100).

Until then the ware waits at its flag; a ware whose destination is gone
waits for the next round too. A site's ware takes the place of one of its
requests; a workshop's counts as on the way.

*In the port:* all of the above, every 80 steps (step + 3 ≡ 0 mod 80).
The game's economy
windows set the distribution, transport order and tools; their changes are
game commands.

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
- **Drawing:** the site's sign (nation sprite 455 and its shadow 456),
  and over it the work done: the materials built in but the last, 100
  each, plus the last one's counter × 100 / 8 (all 100 while the site waits
  for material, once anything is built in), over 100 per material needed,
  at most 100 %. Below 50 % the skeleton (building sprite + 2) and its
  shadow show from the ground up to twice that; from 50 % the whole
  skeleton and, rising by twice the rest, the building and its shadow.

*Approximation:* the storehouse's search range (the game looks within 250
for a storehouse with a builder).

## Storehouse settings

Each storehouse (headquarters, storehouse, harbour) has two settings per
ware and per job, switched for the items selected in its window:

- **Take no more in** (IO.DAT 212, mark 222): products do not go there, and
  settlers going home pick another storehouse (any one if all refuse).
- **Send out** (IO.DAT 211, mark 221): products do not go there either, and
  the storehouse sends its stock out. Every 48-step production round it
  alternates: one ware (the first set to go out that it has, in the
  player's transport order) is put at its flag without a destination, which
  the destination round then finds; or one settler walks to the cheapest
  other storehouse that takes it. Nothing goes out while its flag is full.
- A harbour gathering an expedition wants boards and stones with weight 60
  instead of a storehouse's usual 5.

## The emergency programme

Checked whenever a request for boards or stones finds a storehouse that has
them. With a finished woodcutter and a finished sawmill the programme is off
(if it was on, it ends: letter 9). Otherwise it starts (letter 8) once that
storehouse's stock of the ware is no more than what building the missing
ones takes (the sawmill's boards or stones, and for boards the woodcutter's
too). While it is on, boards and stones go to no building but one
woodcutter's site (while there is no woodcutter) and one sawmill's site
(while there is no sawmill): the first of each that asks. A request held
back counts as not served.
