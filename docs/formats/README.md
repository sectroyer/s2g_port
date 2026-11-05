# Asset file formats

Notes on the data formats used by The Settlers II (Gold Edition, v1.51), as
observed in the shipped data files. Every statement here is checked against the
real files by the parsers in `src/formats/` and the integration tests in `tests/`.

All integers are little-endian unless stated otherwise (IFF chunks are
big-endian). `u8/u16/u32` are unsigned, `s16` signed.

| Document | Files |
|---|---|
| [lst.md](lst.md) | `*.LST` archives and the item ("bob") types they contain |
| [bitmaps.md](bitmaps.md) | pixel encodings: raw, RLE, player-color, shadow |
| [idx_dat.md](idx_dat.md) | `*.IDX` + `*.DAT` named archives (`RESOURCE`, `IO`, `EDITRES`, `EDITIO`) |
| [font.md](font.md) | bitmap fonts (`*.FNT`, font items inside DAT archives) |
| [bob.md](bob.md) | `CARRIER.BOB`, `CARRIER2.BOB`, `JOBS.BOB` animated figure sets |
| [iff.md](iff.md) | `*.BBM`, `*.LBM` palettes and images |
| [map.md](map.md) | `*.WLD`, `*.SWD` maps |
| [terrain.md](terrain.md) | terrain atlas layout, terrain ids, lighting, colour cycling, map objects |
| [text.md](text.md) | `*.ENG` text archives, plain text files, character encoding |
| [sound.md](sound.md) | `SOUND.LST` effects, `SNG_*.DAT` music |
| [cd_audio.md](cd_audio.md) | the CD's music: cue sheets, CD images, the import into MP3 |
| [exe_tables.md](exe_tables.md) | the tables imported from `S2.EXE`, and their cache |
| [original_save.md](original_save.md) | the original game's saved games (`SAVE/*.DAT`), **partial**: WORLD and TRANS read exactly to the end |
| [savegame.md](savegame.md) | the port's own saved games |

Status legend used in the documents: **verified** = all shipped files parse
with this description and the result is consumed exactly to the end;
**partial** = layout known, meaning of some fields still open.
