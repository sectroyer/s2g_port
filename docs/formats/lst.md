# LST archives — verified

Used for most sprite collections: `DATA/MAPBOBS*.LST`, `DATA/MAP*_?.LST`,
`DATA/MBOB/*.LST`, `DATA/CBOB/ROM_BOBS.LST`, `DATA/BOBS/BOAT.LST`, `DATA/IO.LST`,
`DATA/SOUNDDAT/SOUND.LST`, `DATA/MIS?BOBS.LST`, `DATA/CREDITS.LST`, ...
(`DRIVERS/MSSDRVR.LST` is an unrelated text list.)

## Layout

```
u16  magic = 0x4E20          (bytes 20 4E)
u32  count                   number of slots
slot[count]:
    u16  used                0 = empty slot (nothing follows), 1 = item follows
    u16  type                item type, see below (only present if used)
    ...  payload             depends on type
```

Slots are addressed by index; empty slots keep indices stable (e.g. map object
sprites at fixed positions).

## Item types

| type | name | payload |
|---|---|---|
| 1 | sound | `u32 length`, `u8 data[length]` — see [sound.md](sound.md) |
| 2 | RLE bitmap | bitmap header + RLE rows, see [bitmaps.md](bitmaps.md) |
| 3 | font | see [font.md](font.md) |
| 4 | player-color bitmap | bitmap header + player rows, see [bitmaps.md](bitmaps.md) |
| 5 | palette | `u16 unknown (0x0100)`, `u8 rgb[256][3]` (8-bit components) |
| 7 | shadow bitmap | bitmap header + shadow rows, see [bitmaps.md](bitmaps.md) |
| 14 | raw bitmap | see [bitmaps.md](bitmaps.md) |

The same item payloads (without the `used` field) appear inside DAT archives
and as standalone files.

## Observed contents (this installation)

| File | slots | contents |
|---|---|---|
| `MAPBOBS.LST` | 3200 | palette, 754 RLE, 306 shadow, 27 player |
| `MAP00.LST` (and `MAP_?_?.LST` variants per landscape) | 3200 | palette, ~767 RLE, ~309 shadow, ~47 player |
| `MBOB/<NATION>_BOBS.LST` | 550/600 | military buildings / nation sprites with shadows |
| `MBOB/<NATION>_ICON.LST` | 50 | 31 RLE icons |
| `CBOB/ROM_BOBS.LST` | 2600 | 1803 player bitmaps (settlers) |
| `BOBS/BOAT.LST` | 50 | 48 player bitmaps |
| `IO.LST` | 200 | 12 raw + 11 RLE UI images |
| `SOUND.LST` | 200 | 55 sounds (54 PCM + 1 XMIDI) |

Nation prefixes: `ROM` Romans, `AFR` Nubians, `JAP` Asians, `VIK` Vikings; `W*`
variants are the winter landscape versions; `_Y`/`_Z` suffixes are landscape
variants.
