# Saved games of the original game

The original game keeps its saved games in its `SAVE` folder: eleven slots
(900–910), each a set of files named after the slot number, plus one list of
all slots. All numbers are little-endian. Offsets are in bytes from the start
of a file or record; "u16" and "u32" are 2- and 4-byte unsigned values.

| file | size (example) | contents |
|---|---|---|
| `DIR.DAT` | 631 | the slots: in use, their names, which is newest |
| `WORLDNNN.DAT` | ~76 KB | the map layers (an object, class 10001) |
| `TRANSNNN.DAT` | ~213 KB | flags, roads, wares, figures, buildings, stocks, settings… (an object, class 11100) |
| `CNTRLNNN.DAT` | 578 | the control block: clock, landscape, music, players |
| `CONTINNN.DAT` | 2250 | a second raw block of game state |
| `DESKTNNN.DAT` | 916 | the open map windows |
| `MAILSNNN.DAT` | 16 | the player's letters |
| `COMPYNNN.DAT` | ~18 KB | the computer players |

Loading reads WORLD, TRANS, CONTI, CNTRL, DESKT, MAILS and COMPY in that
order, then loads the graphics the game needs (landscape set, nations,
mission sprites, ships) and works out again what is not saved: the road
step from each building to its flag, the seas, the views.

## The object stream

WORLD and TRANS are written by the game's object stream. An object is a u16
class id followed by the fields its class writes; 0 stands for "no object".
Objects may hold other objects, each again with its class id. Classes seen in
saves:

| id | class | on disk |
|---|---|---|
| 1 | memory block | u32 n, then n bytes |
| 10001 | the world | see WORLD |
| 11100 | the transport system | see TRANS |

**Generic record tables.** Most of TRANS is in tables of fixed-size records,
saved as seven u32 and a memory block holding every record, used or free:

| u32 | meaning |
|---|---|
| 1 | capacity (records in the block) |
| 2 | largest capacity it may grow to |
| 3 | growth step |
| 4 | record size |
| 5 | records in use |
| 6 | where the search for a free record starts |
| 7 | highest record in use |

Whether a record is in use is not saved; each table has its own test (below).

## DIR.DAT

| offset | size | meaning |
|---|---|---|
| 0 | 4 | (a counter) |
| 4 | 11 × 57 | one entry per slot 900…910 |

Entry: +0 u16 in use, +3 u32 save counter (the slot with the highest is the
newest: "resume" loads it), +7 the slot's name (zero-terminated game text,
e.g. `'Skorpion'-2:59`). Unused bytes are left as 0xCD.

## WORLD

| offset | size | meaning |
|---|---|---|
| 0 | 2 | class id 10001 (0x2711) |
| 2 | 4 | −1: the layers follow packed |
| 6 | 4 | origin x, y (0, 0) |
| 10 | 4 | width, height |
| 14 | … | layers 0–12 and 14, each a u32 size and its bytes |

A layer whose size equals width × height is stored plain; otherwise it is
packed: the first byte is the escape; the escape followed by a count of 4 or
more and a value is that many values; the escape followed by a smaller count
is the escape byte itself; every other byte stands for itself.

| layer | meaning |
|---|---|
| 0 | altitude |
| 1, 2 | terrain of the upward and downward triangle (bit 0x80 of 2: border node) |
| 3 | roads (2 bits each towards E, SE, SW; bits 6–7 a road touches the node) |
| 4, 5 | object index and type (0x40xx building, 0x80xx flag, others map objects) |
| 6, 7 | first figure on the node, low and high byte (0xFFFF none) |
| 8 | building quality and its status bits |
| 9 | owner (bits 0–2, 7 = nobody); bits 6–7 seen by player 0, 4–5 by player 1 (one per triangle) |
| 10 | influence: strength (bits 0–3), border edges (bits 4–6); bit 7 the game's scratch mark from its last land pass (left on nodes near the claiming buildings; cleared on import) |
| 11 | resources |
| 12 | shading |
| 13 | (a scratch layer, not saved) |
| 14 | sea / land region |

There is no landscape in this file: it is in CNTRL.

## CNTRL

A raw copy of the game's control block.

| offset | size | meaning |
|---|---|---|
| 0 | 4 | the game clock, in steps (about 8 a second; the save reminders come 14400 and 28800 steps after the last save or load) |
| 0x0A | 2 | ships' graphics needed (1: load the ship sprites) |
| 0x0C | 2 | the mission's extra sprite set (0xFFFF none) |
| 0x20 | 1 | landscape (0 greenland, 1 wasteland, 2 winter) |
| 0x29 | 2 | music source (1 MIDI, 2 CD) |
| 0x2B | 2 | the song or track playing |
| 0x49 | 4 | CD player order (0 repeat, 1 random, 2 next) |
| 0x6D | 8 × 8 | the players |

Player entry: +0 u16 in use, +2 nation (as in map files), +3 kind (0 the
human player, others the computer), +4 the computer player's leader (0..11,
which sets its difficulty), +5 that difficulty.

## CONTI

2250 raw bytes: the game's table of regions (the land and sea areas of
layer 14), 250 records of 9 bytes: u8 kind (2 water), u16 x, u16 y (a node
of it), u32 its size in nodes. The game fills it while it floods the map
into regions. *The port* works the regions out itself.

## TRANS

| offset | size | meaning |
|---|---|---|
| 0 | 2 | class id 11100 (0x2B5C) |
| 2 | 4 | width, height |
| 6 | 4 | sizes of the flag and road tables |
| 10 | … | the tables below, in this order |

| # | table | record | stored as | in use when |
|---|---|---|---|---|
| 1 | flags | 36 | own (below) | a u16 ≠ 0 before the record |
| 2 | roads | 18 + 4n | own (below) | a u16 ≠ 0 before the record |
| 3 | wares | 9 | generic | +1 ≠ 0xFF |
| 4 | figures | 18 | generic | +0 ≠ 0 |
| 5 | requests | 12 | generic | +0 ≠ 0xFFFF |
| 6 | buildings | 28 | u16 claim counter, then generic | +0 ≠ 0xFF |
| 7 | storehouses | 141 | generic | +138 ≠ 0xFFFF |
| 8 | harbours | 259 | generic | +0 ≠ 0xFFFF |
| 9 | mission events still to come | 31 | generic | +0 ≠ 0xFF |
| 10 | military buildings | 13 | generic | +0 ≠ 0xFFFF |
| 11 | ship routes | 36 | generic | +1 ≠ 0xFF |
| 12 | economy settings | 1116 | u8 count, then that many records | |
| 13 | soldiers in attacks and fights | 12 | generic | +0 ≠ 0xFF |
| 14 | ships | 170 | generic | (+0 & 7) ≠ 1 |
| 15 | (figures drawn at nodes?) | 4 | generic | +0 ≠ 0xFFFF |
| 16 | player blocks | 10053 | 8 records, raw | |
| 17 | (an index into table 9) | 40 | raw | |
| 18 | catapult stones in flight | 42 | 50 records, raw | +0 ≠ 0 |
| 19 | | | seven u16 (the step counter among them) | |

The file ends right after the last of these.

**Flags and roads** are not generic tables: each starts with four u16 (the
table size, records in use, free search start, highest in use), then for
every record a u16 "in use" and, if set, the record.

Flag record (36 bytes):

| offset | meaning |
|---|---|
| +1 | (flag kind) |
| +2, +4 | node x, y |
| +6 | 6 × u16: the flag at the other end of the road in each direction (E, SE, SW, W, NW, NE; 0xFFFF none) |
| +18 | 6 × u16: the road leaving in each direction |
| +30 | the first ware lying there (the others follow through the wares' +7) |
| +32 | (count) |
| +33 | owner |

Road record, read field by field: u8 in use, u8 state (+1: 1 waiting for
its carrier, 5 served, 6 a donkey road), u16 start flag, u16 end flag, u8
type (1 normal, 2 donkey road, 0 a water way or a road whose carrier has not
arrived yet), u8, u16 (+8: the carrier on its way, 0xFFFF none), u16 (+10:
the traffic, wares picked up; at 100 the road gets a donkey), u16 n, then n × (u16 x, u16 y): the nodes between the two flags.

Ware (9 bytes): +0 type, +1 state (4 or 7 lying at a flag, 5 carried), +2 its
place at the flag (0–7), +3 / +5 (where it goes), +7 the next ware at the
same flag.

Figure (18 bytes):

| offset | meaning |
|---|---|
| +0 | owner (bits 0–2, 7 none: animals), class (bits 3–5: 1 on the roads, 2 on the roads to the building whose request it serves, 3 lost, 4 off-road, 7 stepping into a building), bit 6 walking |
| +1 | job (0xFF a carrier, 22–26 the soldier ranks) |
| +2, +4 | the node x, y; or 0xFFFF and the next figure on the same node (the last of a node's figures holds the node) |
| +12 | its road |
| +14 | the ware it carries, or is about to fetch (0xFFFF none) |

Building (28 bytes):

| offset | meaning |
|---|---|
| +0 | type |
| +1 | its flag |
| +3 | owner |
| +4 | (counter) |
| +5 | a site's construction counter (0xFF waiting for material) |
| +6 | productivity |
| +7 | status: 1 door open, 2 a product waiting, 4 the worker inside (a site: its builder at work), 8 waiting, 16 has its worker, 32 being levelled, 64 under construction, 256 finished, 1024 production stopped (a military building: no gold coins) |
| +9 | (figure: a site's builder) |
| +16 | inputs (4 bytes); the headquarters: its storehouse record. A site: boards, stones (high nibble ordered, low nibble lying there unused) |
| +20 | outputs (4 bytes, 0xFF empty); a military building: its military record; the headquarters: its reserve per rank (high nibble wanted, low nibble held). A site: boards, stones built in |
| +26 | claim order (land is claimed in this order) |

Storehouse (141 bytes): 31 × u16 ware counts, then from +62 30 × u16 people
counts (by job), +138 its building.

Military building (13 bytes): +0 u16 its building, +2 zone (0 inland, 1
centre, 2 border), +4 owner, +5 soldiers on their way, +6 soldiers inside,
+7…+11 soldiers per rank, +12 room for.

Economy settings (1116 bytes per player): the weights of every building type
for every ware, the construction sites' weights, tool weights, the
distribution sliders and the transport order; see
[economy.md](../rules/economy.md#settings).

Player block (10053 bytes): statistics, stock totals and more:

| offset | meaning |
|---|---|
| +0x40 | u16 per building type: how many |
| +0x104 | u16 per job: the people (a running count) |
| +0x142 | u32 the land: a running count kept by the territory changes (within a few nodes of the land owned) |
| +342 | the statistics: 4 time spans × 40 samples × 60 bytes, newest first. A sample: 14 × u16 the wares made per transport group, then u32 land, buildings, inhabitants, merchandise, military, gold, productivity, kills |
| +9942 | u8 per building type: its productivity (worked out every 400 steps) |
| +9974 | the 7 military settings (recruits, defence strength, defenders, attackers, occupation inland, centre, border; 0–100 each) |
| +9981 | u16 per ware: made since the last sample |
| +10043 | u32 gold coins |
| +10047 | u32 enemy soldiers defeated |

## Harbours, ships, fights and mission events (TRANS)

*Harbour* (259 bytes): +0 u16 its building; +2 u16[31] wares and +64
u16[30] people its island wants from overseas; +124 u16[31] and +186
u16[30] the part of that already asked for locally; +246 its player; +247
u8[6] the sea next to each of its neighbours (0xFF none); +253 how long it
has waited for a ship (+1 every 100 steps, up to 250); +254 u16 an
expedition being prepared; +256, +257 the boards and stones gathered for
it; +258 its builder there.

*Ship* (170 bytes): +0 bits 0–2 its state (2 sailing, 3 idle), bits 3–5 its
task (8 transport, 0x18 expedition, 0x20 making room); +1 its player; +2
u16 its figure; +4 u16 the harbour it sails for (an expedition: target x),
+6 an expedition's target y; +8 u16 its route; +10 u16[31] wares and +72
u16[30] people aboard, +151 and +152 their totals; +153 its sea; +154
u16[6] an expedition's harbour sites found by direction; +166 a colony may
be founded where it is; +168 u16 its number.

*Route* (36 bytes): a way, step by step (a ship's, +8): +0 the steps
sailed, +1 their number, +2.. one direction per step.

*Soldier in an attack or fight* (12 bytes): +0 u16 bits 0–2 the fight state
(0 free, 1 waiting for its opponent, 2 fighting, 3 walking to its
opponent, 4 about to, 5 falling, 6 and 7 struck down as side 1 / side 0),
bits 10–12 what it is (attacker, defender or interceptor, going home); +2
its hit points; +3 u16 its figure; +5 u16 its opponent (0xFFFF none); +7
the round counter; +8 u16 an attacker's target building, a defender's
attacker; +10 u16 interceptors already asked for.

*Mission event* (31 bytes): +0 its id; +1 its kind (the script's MET_
commands); +2 s16 its story text, +4 s16 its goal; +6 u16 the mission is
won when it happens; +8 the event counted up when it happens; +9 u8[4] an
end event's events that follow; +13 u8[6] buildings it allows; +19
u16[3] missions it opens (the winning event); +25.. its values (an end
event: +25 how many of its events happened, +26 how many it needs; a
position: +25 u16 x, +27 u16 y; an amount: +25 what, +26 how many). An
event's record is freed when it happens. After the player blocks, 40 bytes
list the events being watched (indices into this table, 0xFF none).

*Work on a node* (table 15, 4 bytes): an animation playing at a node and its
frame; only for drawing.

## DESKT

Per open map window: a u32, 900 bytes and 12 bytes of its state (916 bytes
= one window). Not decoded further.

## MAILS

The post: a u32 counter (the letters' serial numbers), then for each of
the 8 players a u8 (1: the player has a post) and, with it, a u32 count and
that many 28-byte letters:

| offset | meaning |
|---|---|
| +0 | category (the post's filters) |
| +1 | kind (the port's notices use the same numbers: 0 military building occupied, 1 a geologist's find, 15 building lost, 24 under attack ...) |
| +3 | u32 the game clock when it came |
| +7 | u32 its serial number |
| +11, +13 | u16 x, y of what it is about (0xFFFF none) |
| +15 | u16 (a flag) |
| +17 | the building's owner |
| +18 | u16 the building's type (0xFFFF none) |
| +20 | the find of a geologist (u8), a ship, or for some kinds two u32 at +20 and +24 |

## COMPY

The computer players. A common part: 24 bytes (+8 u32 the number of cells
of the planners' map), then 21 bytes per cell. Then one block per player in
the game (CNTRL), the human player's too (its parts empty):

| size | what |
|---|---|
| 634 | job lists, u16 job slots ending at 0xFFFF: +0 top-level jobs (100), +202 new jobs (50), +304 round-robin jobs (100), +506 round-robin cursor, +508 jobs to remove (50), +610 the part running each job type (11), +632 the player |
| 22 × | a planner: u16 present; if present u16 its number and its fields from its +6 (sizes by number: 5 124, 9 26, 10 6, 11 10, 12 6, 13 8, 14 678, 15 20, 17..21 40, others none) |
| 300 × | a job: u16 present; if present u16 its type, its first 22 bytes, then the type's own fields from its +26 (sizes by type 0..10: 8, 32, 8, 8, 16, 12, 10, 12, 28, 40, 40) |

A job's first 22 bytes: +0 u16 flags (1 started, 2 waiting for a part, 4
round-robin, 8 done), +2 type, +4 its slot, +8 u32 the step it was made,
+12 parent, +14 next sibling, +16 first child, +18 the part told about its
result, +20 the part running it (0xFFFF none). The planners and job types
are described in [../classic_ai.md](../classic_ai.md): planner 9 expansion
(+6 counter, +8 and +12 u32 storehouse cursors), 10 roads (+6 counter, +8 u32
flag cursor), 11 storehouses (+6 counter, +12/+14 cell), 12 economy (+7
large-site counter, +8/+10 cell), 13 attacks (+6 counter, +8 military-record
cursor, +10 counter, +12 player for headquarters), 14 stock (+6 counter,
+8/+26/+44 queued, timer and cooldown per kind, +62 100 requests of 6 bytes:
u8 kind (0xFF free), u8, s16 x, s16 y; +662 settings applied, cleared on
loading; +664 u32 storehouse cursor), 15 defence (+6 counter, +8/+10 cell),
17 military settings (u32: +6 counter, +10 mode, +14 countdown, +18 last
pick, +22 set, +26 counter to the next pick).

## In the port

`parseOriginalSave()` reads WORLD, CNTRL and TRANS, and `Game(OriginalSave)`
carries the game on (`s2g --original-save PATH/WORLDNNN.DAT`):

- the map layers are taken as they are, without the flags, buildings and
  roads, which are placed again through the port's own network;
- settlers walking to a building or home (on the roads or off them) go into
  a storehouse, and the buildings ask for them again; a quarry or fishery
  stops for good only when its search finds nothing at all;
- every road gets its carrier, and a donkey road its donkey too (the
  figures walking the roads are not carried over);
- the statistics go on from the save's samples (all four time spans), with
  the wares made since the last sample, the coins and the enemies defeated;
- a game saved during a chapter of the campaign goes on with that chapter:
  the chapter is found by its events still to come, the events that
  happened count as done (their buildings stay allowed), and the end
  events' counts and the events being watched are the save's;
- the computer players go on with their plans: their job lists, planners
  and jobs (flags, buildings and military records by the port's numbers);
- a building's owner is its flag's owner, as the game has it (its byte +3
  is the player who built it, which a capture does not change);
- buildings keep their owner, finished state, worker, claim order, the
  headquarters' reserve, stocks and soldiers; sites keep the materials built
  in and lying there (materials on their way are ordered again);
- wares lying at flags stay there and find their destinations again; a
  ware being carried is put down at the nearer end of its carrier's road;
- soldiers and builders walking the roads go back into a storehouse; a
  site's builder at work (site status bit 4) stays at his site and its
  missing materials are ordered; planers (job 20) go back into a storehouse;
- every road keeps its traffic count (+10), so donkey roads come when they
  would in the game;
- the players' economy and military settings are taken;
- every road gets a carrier at once (none is taken from a storehouse);
- land is worked out again by the port's rules;
- the game time goes on from the save's clock;
- the player's letters are in the post again, with their times;
- the statistics go on from the game's history;
- harbours keep their records in the save's slots (what their islands wait
  for and have sent for, the waiting age, an expedition being prepared with
  what it has gathered; what it lacks is asked for again); the seas are
  numbered again and the save's sea numbers mapped through the harbours;
- ships lie or sail where their figures are, with their task, cargo,
  number, harbour or target and an expedition's ways; a ship under way
  plans its way to the same place again; the players' ship counts go on;
- a figure stepping into a building (class 7; the game counts him there
  only once he is in): a soldier goes into his own occupied military
  building, anyone else into a storehouse;
- the requests for workers and soldiers keep their slots; the computer
  players' plans go on (above);
- other figures under way (workers out at work, who are home again in
  their buildings; soldiers in attacks and fights, geologists, scouts) and
  the windows are not carried over yet.

The port's own saved games are a different format: see
[savegame.md](savegame.md).
