# Figures (settlers) — partial

## Simulation scheduler

Every simulation step the game advances a cycle counter (modulo 11520) and
runs its subsystems on fixed periods:

| period (steps) | work |
|---|---|
| 1 | every figure (walking, decisions, work) |
| 2 | buildings |
| 16, 240 | job/production bookkeeping |
| 48 (extra flag every 960) | buildings |
| 32, 80, 100, 400, 500 | other subsystems (to be identified) |
| 180, 720, 2880, 11520 | statistics samples |

## Figure records

18 bytes each. Byte 0: bits 0–2 player (7 = special figures such as ships),
bits 3–5 class, bit 6 walking. The figure's node is kept in words 2 and 4
(chained through word 4 when it is inside something). Byte 7 is the distance
left of the current step, the low 5 bits of byte 8 its speed, the top 3 bits
of byte 8 the walking direction.

## Walking

Starting a step to the next node: the figure moves into that node's figure
list, `distance = 256 - speed`. Every simulation step `distance -= speed`
(clamped at 0); at 0 the walking bit clears and the figure decides again.
The speed comes from the altitude change of the step (`to - from`, low 7
bits), taking the next value of a shared 4-entry rotation:

The game has four speeds each for uphill (more than +1), level and downhill
(less than -1) steps, imported from the player's S2.EXE
([../formats/exe_tables.md](../formats/exe_tables.md)).

A level step takes about 17 simulation steps (about 2 seconds).

A step through a building's door (out to its flag, or in from it), and a
soldier's step to its opponent when a fight starts, go at a fixed speed of
14 instead, without taking a value of the rotation.

## Drawing

A walking figure is drawn between the previous node and its node by the
step's progress, as a body plus an overlay from a figure set (`JOBS.BOB` for
settlers by job, `CARRIER.BOB` for carriers with a ware):

- body index `frame + 8 * dir + 48 * variant`;
- link index `dir + 6 * variant + 12 * frame + 96 * item` (item = job or
  carried ware) gives the overlay picture (from overlay blob `dir`) and its
  y offset.

### Which set and block

A per-nation job table (8 bytes per job, 72 jobs per nation) chooses the
figure set (byte 0: 1 = `JOBS.BOB`), the block `item` (byte 1) and the body
variant (byte 2). Byte 3 is the tool a helper needs to take this job
(255 = none): woodcutter axe (17), fisher rod and line (23), forester and
planer shovel (21), carpenter saw (18), stonemason and miner pick-axe (19),
hunter and scout bow (27), farmer scythe (24), baker rolling pin (26),
butcher cleaver (25), smelter and minter crucible (22), metalworker
tongs (16), armorer, builder, geologist and shipwright hammer (20). A carrier with a ware uses `CARRIER.BOB` with the ware's
graphic as the item; without one it uses `JOBS.BOB` block 0.

| job | block | variant | job | block | variant |
|---|---|---|---|---|---|
| 0 helper | 0 | 0 | 18 | 4 | 1 |
| 1 | 5 | 0 | 19 builder | 23 | 0 |
| 2 | 12 | 0 | 20 | 22 | 0 |
| 3 | 8 | 0 | 21 | 26 | 0 |
| 4 | 6 | 0 | 22–27 soldiers | nation base + rank | 0 |
| 5 | 7 | 0 | 28 | 25 | 0 |
| 6 | 20 | 0 | 29 donkey | 25 | 0 |
| 7 | 13 | 0 | 30 | 13 | 0 |
| 8 | 16 | 1 | 31–35 | 54–58 | 1 |
| 9 | 17 | 1 | | | |
| 10 | 15 | 0 | | | |
| 11 | 10 | 0 | | | |
| 12 | 3 | 1 | | | |
| 13 | 14 | 0 | | | |
| 14 | 24 | 0 | | | |
| 15 | 11 | 0 | | | |
| 16 | 9 | 0 | | | |
| 17 | 18 | 0 | | | |

Soldier blocks: Romans 30–35, Vikings 36–41, Japanese 42–47, Africans 48–53.

## Carriers

Building a road requests a carrier: a helper leaves the player's
headquarters, walks along the road network to the new road and waits in its
middle. Its position on the road is an index: 0 = start flag, 1..n = road
nodes, n + 1 = end flag; the middle is (n + 1) / 2.

Carrier sub-states: idle, fetching, carrying, delivering into a building,
returning out of it.

- **Idle** in the middle: every third step (offset by the figure's number)
  it looks at both end flags for a ware that is to leave by its road, and
  goes to fetch it.
- **Fetching:** at the flag it takes the ware off the flag and carries it to
  the other end.
- **Carrying:** if the ware's destination is the building at that flag, the
  carrier walks into the building (north-west), hands it over and walks back
  out. Otherwise it puts the ware down on the flag (a flag holds 8 wares);
  if the flag is full and a ware there waits to go back along its road
  (the first in transport order), it swaps them: puts its ware in that
  slot and carries the other back (a carrier on its way to fetch that one
  is called off); with none, it waits one node short of the flag.
- After putting a ware down it takes a ware waiting at that flag for its own
  road right away if there is one, else it goes back to the middle.

See [economy.md](economy.md) for where wares come from and how they find
their way.

*In the port:* all of the above. Donkeys, other jobs and the other scheduler
periods are still to do.

## Going home, and lost settlers

A settler going home (a builder whose site is finished, a geologist or a
scout back at his flag, and others in the game) looks along the roads for
the nearest storehouse within a cost of 250 that takes his job in. With one
he walks there by road and goes into its stock.

With none in reach he is lost (figure class 3). What he carries is lost,
and he has 30–129 steps (a soldier 254). At each of his steps:

- his time goes down; at none he dies, leaving his remains (object
  0xD7AF) on his node if it is empty;
- one lost settler a step (the first to get there) looks for the nearest
  storehouse of his player, in a straight line, that takes his job in; if
  he can walk to its flag off-road (60 steps at most) he goes there and in;
- otherwise he wanders to a passable neighbour not taken by a fight,
  turning by one direction having 6 extra chances; with none he dies.

When a building is destroyed (demolished, burnt or taken away by the land
it stands on), everyone inside comes out lost at its node: its worker, a
military building's soldiers, every person in a storehouse's stock, a
site's builder at work; settlers just going in or out are lost too.

When a road is taken away, every settler on it is lost at once (but those
already lost, walking off-road, at work or standing): its carrier and
donkey too.

A settler whose building is gone while he is on his way (to work, or back
from his work) goes home from the flag he stands on, or is lost. A soldier
goes home to his own building (the military building or storehouse he came
from); with that gone he is lost. Soldiers a military building does not
need go by road to a storehouse within 250, or are lost.

*In the port* all of these follow the game's rules.
