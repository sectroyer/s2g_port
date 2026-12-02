# Workers and production

## Workers

A finished civil building (category 1) with a worker job (building type
byte 3) gets that worker from the storehouse. The worker walks there along
the roads and enters the building.

## Building state

Besides the wait counter, a civil building keeps up to 4 output slots
(type byte 6) holding finished products, its input stock, and flags:
worker at home, waiting between cycles, has output, and production stopped.

## Recruiting

If the storehouse has no worker of the job, a helper takes the job's tool
(byte 3 of the job table in [figures.md](figures.md)) and becomes one.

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

- Types 0–4 and 6 do nothing: their worker brings the product, and puts it
  down at the building's flag as he comes past it on the way in (a new ware
  that looks for its destination; with the flag full it is lost). It never
  goes into the building's output slots.
- Metalworks 13: a tool (wares 16–27), picked at random with weights from
  the player's tool settings (see [economy.md](economy.md)). With every
  weight at 0 it makes nothing.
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
| 0 | fisher | 8 | 3 |
| 1 | farm: harvest | 2 | 3 |
| 2 | farm: sow | 2 | 4 |
| 5 | woodcutter | 6 | 5 |
| 6 | forester | 6 | 8 |
| 7 | quarry | 8 | 2 |
| 9 | hunter | 21 | 1 |
| 11 | well | 2 | 1 |
| 12–15 | gold, iron, coal, granite mine | 2 | 1 |
| 3, 4, 8, 10 | other figures | | |

Kinds 11–15 test the building's own node first, then the rings.

Ring i (1..radius) starts one step north-west of the previous ring's start
and walks i steps each to the east, south-east, south-west, west,
north-west and north-east. Every node that passes the test is a candidate;
the search stops when the maximum is reached. One candidate is chosen at
random.

- **Woodcutter test:** a grown tree (type 0xC4–0xC7, stage 3, not falling)
  of a species that can be felled. The tree-species table (4 bytes per
  species) has byte 0 = can be felled: every species except 5.
- **Forester test:** building-quality bit 0x08 clear (plain land with no
  obstacles around); a small decoration may stand there, and the node need
  not be the player's. Next to a field the bit is set, so fields are never
  sown side by side.

- **Quarry test:** granite (type 0xCC–0xCF). Each stone lowers its size
  (index & 7, 1..6) by one; the rock is gone after the last.
- **Fisher test:** water in all six triangles around the node, and fish in
  the resource layer (`(r & 0x18) == 0`, amount `r & 7` > 0). Each catch
  takes one.
- **Farm:** first harvest a ripe field (type 0xD0–0xD3, stage `index & 7` = 3;
  the farmer is job 7). If there is none, sow a field on a node where a tree
  could be planted (the sower is job 30).
- **Mines (18 gold, 19 iron, 20 coal, 21 granite):** need at least one
  food in store (fish, bread or meat, bytes 8–10). The test is a mountain
  resource (`r & 0xE0` = 0x40) of the mine's kind (`r & 0x18`: gold 0x10,
  iron 0x08, coal 0x00, granite 0x18) with amount > 0. One unit of the
  resource and the first food in store are used up and the cycle starts;
  the miner stays inside.
- **Well:** ground water (`r & 0xE0` = 0x20, `r & 0x18` = 0, amount > 0);
  nothing is used up.
- **Quarry, fisher, mines and well:** when the search finds nothing, they report it once
  and stop looking for good. (The game shows this only by the letter and the
  productivity at 0; *in the port* the building's window also says it in red under
  its productivity, with the letter's words, to tell it from its neighbours.)

The worker leaves through the building's flag and walks off-road to the
place. That path is found with the same breadth-first search as roads, at
most 60 steps, over nodes whose quality bit 0x10 is clear.

## Trees

The world sweep runs every step and handles one map row per two calls; the
row counter runs 0..255, and rows past the map height are skipped. A tree
that is not grown and not falling (index bit 0x08) grows one stage (index
+ 0x10). So a tree grows one stage every 512 steps, from seedling to grown
in 1536 steps (about 3 minutes).

## Fields

The world sweep also ripens fields. A third row counter advances every
1, then 2, sweep calls in turn (a row every 3 steps on average). Each field
in the row that is not ripe grows one stage (index + 1). A field ripens
from 0 to 3 in about 2300 steps.

## In the port

Workshops follow the rules above: storehouses send their inputs up to the
amounts in bytes 12–15, one ware per building and dispatch round. The
sawmill, mill, bakery, brewery, smelter, mint, metalworks, armory,
slaughterhouse, pig farm, shipyard (boats) and well all produce this way.
Woodcutter, forester, quarry, fisher and farm work as above:

- The woodcutter fells the tree and the tree falls through its 4 falling
  sprites. He carries the wood home (drawn with the ware's figure from
  `CARRIER.BOB`) and the wood goes onto the flag, addressed to the
  storehouse.
- The quarry worker brings stones, the fisher fish (standing on the shore
  next to the water node), the farmer grain; sowing places field stage 0.
- The forester plants a seedling of species 0, 1, 2, 6, 7 or 8 (those the
  tree table marks plantable), on every landscape: the game draws 1..199 for
  each and takes the highest (*in the port* one draw among them, the same
  odds).

With the game's animations loaded ([../formats/anim.md](../formats/anim.md)),
the woodcutter, stonemason, forester, sower, farmer and fisher work for as
long as their animation runs. The animation also makes the tree fall and
leave a stump, and plays its sounds. Without the animations (e.g. in tests)
the fixed times below are used.

A workshop's product is carried out by its worker: in the building round,
with a product made and the worker in, he walks the step from the door to
the flag with it (drawn with the ware), sets it down and walks back in;
production waits meanwhile. With the flag full he waits inside for the
next round.

*Approximations:*
- Work times (felling 64 steps, falling 4 × 6 steps, planting 48 steps).
(The search takes only places in the building's land region, as the
game's does for all but the fisher, mines and well; geologists and scouts
in their flag's, hunters in their own. The port's land regions agree with
the game's region layer on the original's saves.)

The donkey breeder's donkey goes to a road that needs one, or else to the
storehouse (see above).

The hunter is described in [animals.md](animals.md).

A harvested field leaves its stubble: object 0xD680 | (5 × its look + 36)
(the field's picture of stage 4), which goes in the world sweep like a
stump. Sowing picks one of two looks at random (0xD000 | look << 8).

## Geologists

A geologist (job 21, tool hammer) is sent to a flag:
- He examines 15 places, each found with the search kind 3: within 12 of
  the flag, up to 20 candidates, one at random. A place must be passable
  with no object.
- At each place he plays his animation (record 3507: hammering, sounds 6
  and 31), then puts up a sign.
- After the fifteenth place he goes home.

The sign says what lies there:
- **On a mountain** (all six triangles mountain): the node's mountain
  resource, if any. Coal, iron, gold and granite give sign kinds 2, 0, 1, 3.
- **Elsewhere** on buildable or desert land: ground water gives sign kind 4.
- **Otherwise** kind 5, nothing.

The sign is object `0xD800 | kind << 7 | size << 5 | 12`:
- its size is `(amount − 1) / 2`, at most 2 (water always 0);
- the 12 counts down in the world sweep's field pass, and at 0 the sign
  goes;
- it is drawn as map archive `680 + 3 × kind + size` (iron rust-red, gold
  yellow, coal black, granite grey, water blue, nothing blank).

Every sign of a kind sets the player's "found" flag for it, which the
missions' FOUND goals check.

*In the port:* all of the above.
- Without the animations he works 32 steps per place.
- In the app, the flag window has a "send geologist" button.


## Stopping production

A building's window has a button to stop and start it (gears, IO.DAT
icons 196 running / 197 stopped). A stopped building starts no new work
cycle (a cycle under way still ends and its product goes out) and asks for
no inputs. On a military building the same button stops its coins (icons
227 / 226): it asks for no more, and requests not yet sent are called off.
