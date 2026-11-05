# Saved games of the original game

A save slot `NNN` is a set of files in the game's `SAVE` folder:

| file | contents |
|---|---|
| `WORLDNNN.DAT` | the map layers (an object, class 10001) |
| `TRANSNNN.DAT` | flags, roads, buildings, figures, wares and the rest of the economy (an object, class 11100) |
| `CONTINNN.DAT` | a raw block of 2250 bytes of game state |
| `CNTRLNNN.DAT` | a raw block of 578 bytes: control state |
| `DESKTNNN.DAT` | the open windows |
| `MAILSNNN.DAT` | the player's messages |
| `COMPYNNN.DAT` | the computer players |
| `DIR.DAT` | the list of slots and their names |

Objects are written by the game's object stream: a u16 class id, then the
object's own fields, all little-endian. An object may contain other objects,
each again with its class id.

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
| 3 | roads (2 bits each towards E, SE, SW) |
| 4, 5 | object index and type |
| 6, 7 | first figure on the node, low and high byte (0xFFFF none) |
| 8 | building quality |
| 9 | owner (bits 0–2, 7 = nobody); bits 6–7 seen by player 0, 4–5 by player 1 (one per triangle) |
| 10 | influence: strength, border edge bits |
| 11 | resources |
| 12 | shading |
| 13 | (a scratch layer, not saved) |
| 14 | sea / land region |

There is no landscape in this file: it is in `CNTRL`.

## CNTRL

| offset | size | meaning |
|---|---|---|
| 0 | 4 | the game clock |
| 0x20 | 1 | landscape (0 greenland, 1 wasteland, 2 winter) |

## TRANS

After the class id: width, height and the sizes of the flag and road tables,
then the tables in this order. Most are generic record tables, saved as
seven u32 (capacity, maximum, growth step, record size, used count, free
search start, highest used index) and a memory-block object (class 1: a u32
size and the bytes of every record, used or not).

| table | record | used when | contents (as far as the port reads it) |
|---|---|---|---|
| flags | 36 | a u16 before each record ≠ 0 | +2 x, +4 y, +6 neighbour flag per direction (E, SE, SW, W, NW, NE), +18 road per direction, +30 first ware lying there, +33 owner |
| roads | 18 + 4n | a u16 before each record ≠ 0 | +0 in use, +1, start flag, end flag, +2 type (1 normal, 2 donkey, 0 water), +3, +4, +16, n, then n nodes (x, y words) between the flags |
| wares | 9 | +1 ≠ 0xFF | +0 type, +1 state (4, 7 at a flag, 5 carried), +2 place at the flag, +7 next ware at the flag |
| figures | 18 | +0 ≠ 0 | +0 owner (bits 0–2, 7 none), class (bits 3–5: 1 on the roads), 0x40 walking; +1 job (0xFF carrier); +2 x, +4 y, or 0xFFFF and +4 the next figure on the same node; +12 road, +14 ware carried (or about to be fetched) |
| requests | 12 | +0 ≠ 0xFFFF | |
| buildings | 28 | +0 ≠ 0xFF | preceded by the claim counter (u16). +0 type, +1 flag, +3 owner, +7 status (1 door open, 2 a product waiting, 4 worker inside, 8 waiting, 16 has its worker, 64 under construction, 256 finished), +16 inputs / storehouse, +20 outputs / military record / the headquarters' reserve (per rank: high nibble wanted, low nibble held), +26 claim order. A site: +5 construction counter, +16 / +17 boards / stones (high nibble ordered, low nibble lying there unused), +20 / +21 built in |
| storehouses | 141 | +138 ≠ 0xFFFF | 31 ware counts, 30 people counts (u16), +138 building |
| (harbours?) | 259 | | |
| (unknown) | 31 | | |
| military | 13 | +0 ≠ 0xFFFF | +0 building, +2 zone, +4 owner, +5 soldiers coming, +6 inside, +7..+11 per rank, +12 room for |
| (routes?) | 36 | | |
| economy settings | 1116 | | a u8 count, then that many records (not a generic table); layout in [economy.md](../rules/economy.md) |
| (fights?) | 12 | | |
| (ships?) | 170 | | |
| (node figures?) | 4 | | |
| player blocks | 10053 | | 8 raw records; +9974 the 7 military settings |
| | 40 | | 40 raw bytes |
| catapult stones | 42 | +0 ≠ 0 | 50 raw records |
| | | | seven u16 (the step counter among them) |

## CNTRL players

From offset 0x6D, eight 8-byte entries: u16 active, nation (as in map files),
kind (0 the human player).

## In the port

`parseOriginalSave()` reads WORLD, CNTRL and TRANS, and `Game(OriginalSave)`
carries the game on (`s2g --original-save PATH/WORLDNNN.DAT`):

- the map layers are taken as they are, without the flags, buildings and
  roads, which are placed again through the port's own network;
- buildings keep their owner, finished state, worker inside, claim order,
  the headquarters' reserve, stocks and soldiers; sites keep the materials
  built in and lying there (materials on their way are ordered again);
- wares lying at flags stay there and find their destinations again; a
  ware being carried is put down at the nearer end of its carrier's road;
- soldiers and builders walking the roads go back into a storehouse;
- the players' economy and military settings are taken;
- every road gets a carrier at once (none is taken from a storehouse);
- land is worked out again by the port's rules;
- other figures under way (workers out, soldiers in the field, geologists,
  scouts), requests, statistics and the computer players' state are not
  carried over yet.
