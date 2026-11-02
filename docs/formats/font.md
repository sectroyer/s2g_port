# Fonts (type 3) — verified

Found as items `font09`, `font11`, `font14` in `RESOURCE.DAT`/`EDITRES.DAT` and
as the standalone file `DATA/IO/FONT14.FNT` (which starts with `u16 type = 3`).

```
u8   dx                      nominal glyph cell width
u8   dy                      nominal glyph cell height
glyph[223]:                  character codes 32..254
    u16  type                0 = no glyph; otherwise an item type (always 4)
    ...  payload             player-color bitmap (see bitmaps.md), if type != 0
```

The glyph bitmap width is the advance width. Player-color pixels let text be
tinted (the color ramp selects the text color).

`FONT14.FNT` ends with two extra zero bytes after glyph 254 (an empty slot
for code 255).

Character codes index glyphs directly; see [text.md](text.md) for which code
points carry which letters in this edition.
