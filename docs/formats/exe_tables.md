# Tables imported from S2.EXE

Most of the game's rules live in its data files, but a few tables exist only
inside the program, `S2.EXE` (The Settlers II™ Gold, version 1.51).
S2G_Port carries none of their values. On the first start it reads them from
the player's own `S2.EXE` and keeps them in a cache file.

## Finding a table

The source (`src/core/exe_tables.cpp`) knows each table only by its size and
two 64-bit hashes of its bytes:

- a polynomial hash `h = h·P + b` (P = 0x100000001B3, wrapping at 2^64), which
  rolls along the program one byte at a time, so a table is found wherever the
  program has it;
- FNV-1a, to confirm a match.

If any table is missing the program is not supported, and the app says which
tables could not be found.

| table | bytes | layout |
|---|---|---|
| buildings | 864 | 32 building records of 27 bytes ([../rules/buildings.md](../rules/buildings.md)) |
| computer player profiles | 1432 | 4 × 179 u16 ([../classic_ai.md](../classic_ai.md)) |
| terrain edges | 588 | [self group 14][landscape 3][neighbour group 14] u8, 1 = the neighbour's edge is not drawn ([terrain.md](terrain.md)) |
| fight animations | 560 | [nation 4][rank 5][side 2][7] u16: blow, hit delay, block, two dodges, being hit, ready ([../rules/military.md](../rules/military.md)) |
| building animations | 256 | [nation 4][building type 32] u16, 0xFFFF = none ([anim.md](anim.md)) |
| sound effects | 284 | 71 × (u8 volume, u8 variation, u16 rate in Hz) ([sound.md](sound.md)) |
| ship wares | 31 | u8 weight per ware ([../rules/ships.md](../rules/ships.md)) |
| ship people | 30 | u8 weight per job |
| walking speeds | 12 | u8 × 4 each: uphill, level, downhill ([../rules/figures.md](../rules/figures.md)) |
| building places | 4608 | [nation 4][building type 32] records of 36 bytes: the door at 2–5 (two s16), the builder's six spots at 18–29 ([../rules/buildings.md](../rules/buildings.md)) |

## The cache

`tables.dat` sits in the user's application data folder (on macOS
`~/Library/Application Support/s2g/s2g/`). It is used only if it was made
from the same `S2.EXE`; otherwise the program is read again and the cache
rewritten.

| bytes | field |
|---|---|
| 4 | magic `S2GT` |
| u32 | version (2) |
| u64 | size of the S2.EXE it came from |
| u64 | FNV-1a of that S2.EXE |
| per table, in the order above | u32 size, then the bytes |

Each table's FNV-1a is checked again when the cache is loaded.

## Tests

`s2tests` imports the tables from `S2_GAME_DIR`. Without it, the tests of
the game's rules (suite `game_tables`) are left out.
