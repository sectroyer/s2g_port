# Bitmap encodings — verified

All pixel values are 8-bit palette indices. The palette is supplied separately
(usually `GFX/PALETTE/PAL5.BBM`, or a palette item in the same archive).

## Raw bitmap (type 14)

```
u16  unknown = 1
u32  length                  = width * height
u8   pixels[length]          row-major, no transparency
s16  nx, ny                  hotspot (origin) inside the image
u16  width, height
u8   unknown[8]              observed: 00 00 02 01 F4 06 70 00
```

Note the pixel data comes **before** the dimensions.

## Common header for types 2, 4, 7

```
s16  nx, ny                  hotspot: pixel (nx, ny) of the image is drawn at the anchor
u32  unknown = 0
u16  width, height
u16  unknown = 1
u32  length                  size of the data block that follows
u8   data[length]
```

`data` starts with `u16 rowOffset[height]` (offsets relative to the start of
`data`), followed by the encoded rows. Rows may be shared/padded; always seek
to `rowOffset[y]` before decoding row `y`.

## RLE bitmap (type 2)

Each row is a sequence of pairs, terminated by `0xFF`:

```
repeat until x >= width:
    u8 n        n opaque pixels follow
    u8 px[n]
    u8 t        t transparent pixels
u8 0xFF
```

A pair is always complete — the trailing transparent count is present (often 0)
even when the row is already filled.

## Player-color bitmap (type 4)

Each row is a sequence of commands decoded until `x == width` (no terminator):

| byte `b` | meaning |
|---|---|
| `0x00–0x3F` | `b` transparent pixels |
| `0x40–0x7F` | `n = b - 0x40` literal pixels follow (`u8 px[n]`) |
| `0x80–0xBF` | `n = b - 0x80` player-color pixels, one `u8 shade` follows; pixel = player color base + shade |
| `0xC0–0xFF` | `n = b - 0xC0` repetitions of one `u8 px` that follows |

Player-color pixels are recolored per player at draw time (index offset within
the player's 4-shade color ramp).

## Shadow bitmap (type 7)

Rows are pairs of counts, terminated by `0xFF`:

```
repeat until x >= width:
    u8 s        s shadow pixels (darken what is underneath)
    u8 t        t transparent pixels
u8 0xFF
```

As with RLE, the pair is always complete, and it has the same shape as an RLE
pair without the color bytes. (The opposite order decodes without errors too,
but gives inverted shadows; the order was confirmed by rendering.)
