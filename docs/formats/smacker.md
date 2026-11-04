# Smacker video (SMK2) — verified

`VIDEO/INTRO.SMK`, the game's introduction: SMK2, 320×200, 2224 frames of
66.56 ms (about 2.5 minutes), one audio track of compressed 8-bit stereo at
22050 Hz. All numbers little-endian; bit streams are read from the lowest
bit of each byte first.

## Header (104 bytes)

```
0    4   "SMK2" (or "SMK4")
4    u32 width, u32 height, u32 frames
16   s32 frame rate: > 0 ms per frame, < 0 units of 10 µs, 0 = 100 ms
20   u32 flags (1 ring frame, 2 interlaced, 4 doubled lines)
24   u32 audio size[7] (largest chunk of each track)
52   u32 trees size
56   u32 sizes of the four trees once unpacked (mono map, mono colours, full, type)
72   u32 audio rate[7]: bit 31 compressed, 30 present, 29 16-bit, 28 stereo, low 24 bits Hz
100  u32 0
```

Then `frames` × u32 frame sizes (the low 2 bits are flags), `frames` bytes
of frame types (bit 0 a palette chunk, bits 1..7 a chunk for audio track
0..6), the trees (`trees size` bytes), then the frames.

## Huffman trees

A small tree holds 8-bit values: a 1 bit is a branch (the 0 child, then
the 1 child), a 0 bit a leaf followed by 8 bits of value. It is preceded by
a "present" bit and followed by one more bit.

Each of the four big trees (mono map, mono colours, full, type) is: a
"present" bit; a small tree for the low byte and one for the high byte;
three 16-bit escape values; then the big tree, where each leaf is the
low-tree value | high-tree value << 8; a leaf whose value is an escape
becomes a "last value" leaf; one more bit. A missing tree always gives 0
and reads nothing.

Decoding a big-tree value: walk the tree; a last-value leaf k gives
last[k]. Then the value is remembered: if it differs from last[0], last[2]
= last[1], last[1] = last[0], last[0] = value. The last values start at 0
in every frame.

## A frame

1. A palette chunk (if flagged): a byte n, the chunk is 4n bytes in all.
   Commands against the previous palette: `1sss ssss` keeps s+1 entries;
   `01ss ssss` + byte i copies s+1 entries from old index i; otherwise the
   byte and the next two are a new colour (6 bits each, widened as
   `v << 2 | v >> 4`).
2. The flagged audio chunks: u32 size (with itself) and the data.
3. The rest is the picture, in 4×4 blocks row by row. A type value t gives
   the kind (t & 3) and how many blocks it covers (runs table: 1..59, then
   128, 256, 512, 1024, 2048 at index (t >> 2) & 63):
   - 0 mono: per block a colour pair (high byte for 1 bits, low byte for 0)
     and a 16-bit map, a bit per pixel from the lowest, row by row;
   - 1 full: per row two values, the first for pixels 2 and 3, the second
     for pixels 0 and 1 (low byte the left pixel);
   - 2 unchanged;
   - 3 solid: every pixel t >> 8.

## Audio

A chunk: u32 unpacked size, then bits: present, stereo, 16-bit; one small
tree per channel (two for 16-bit samples); the first sample of each
channel (8 bits each, the second channel first); then for every further
sample a delta from its channel's tree (signed), channels alternating.

*In the port* the introduction plays when the game starts (before the
title) and from the main menu's "introduction"; a click or a key ends it.
