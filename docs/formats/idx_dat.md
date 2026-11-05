# IDX + DAT named archives — verified

Pairs: `DATA/RESOURCE.IDX/.DAT`, `DATA/EDITRES.IDX/.DAT`, `DATA/IO/IO.IDX/.DAT`,
`DATA/IO/EDITIO.IDX/.DAT`.

## IDX

```
u32  count
entry[count]:                28 bytes each
    char name[16]            NUL-padded, e.g. "font11", "back_00"
    u32  offset              byte offset of the item in the DAT file
    u8   unknown[6]          observed all zero
    u16  type                item type (same codes as LST, see lst.md)
```

## DAT

At each `offset`: `u16 type` (repeats the IDX type), followed by the item
payload exactly as in an LST slot (without the `used` field).

## Observed contents

- `RESOURCE` (57 entries): fonts `font09`, `font11`, `font14`; palette
  `roemerpal`; road/terrain masks `msk_*`; cursors `hand*`; window frame and
  title bar pieces, window buttons (`*icup`/`*icdn`/`*icsl` = up/down/selected).
- `IO` (264 entries): 18 raw backgrounds `back_*` and 246 RLE UI icons.
- `EDITRES`/`EDITIO`: the same for the map editor.

## REMAP.DAT and MASKS000.DAT

`DATA/REMAP.DAT` (260 bytes) is written by the game itself, as an object of
class 6: a 256-entry colour table that maps each colour of `PAL5.BBM` to
the one nearest its mix with grey (128, 128, 128), for drawing things
dimmed (the world campaign map darkens the continents not open yet with
it). The installation carries it, and the port reads it as it is: a 4-byte
header, then the new colour of each of the 256.
`DATA/MASKS/MASKS000.DAT` (12 bytes) holds one small object (class 10100);
the port does not need it.
