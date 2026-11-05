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

## In the port

`parseOriginalWorld()` and `parseOriginalControl()` read these two files, and
`World(OriginalWorld, landscape)` builds the port's world from them. The
remaining files are still being worked out.
