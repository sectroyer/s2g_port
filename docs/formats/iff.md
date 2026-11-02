# IFF images and palettes (BBM / LBM) — verified

Files: `GFX/PALETTE/*.BBM`, `GFX/TEXTURES/*.LBM`, `GFX/PICS/*.LBM`,
`GFX/PICS/MISSION/*.LBM`. Standard EA IFF-85, all chunk sizes big-endian, chunks
padded to even length.

```
"FORM" u32be size  "PBM "
  "BMHD" u32be 20
      u16be width, height, s16be x, y
      u8 planes (8), u8 masking, u8 compression (0 = none, 1 = ByteRun1)
      u8 pad, u16be transparentColor, u8 xAspect, u8 yAspect,
      s16be pageWidth, pageHeight
  "CMAP" u32be 768           u8 rgb[256][3], 8-bit components
  "BODY" u32be size          chunky 8-bit pixels (PBM = one byte per pixel),
                             rows of `width` bytes (padded to even)
  "CRNG" u32be 8             colour cycling range:
      s16be pad, s16be rate (16384 = 60 steps/s, 0 = off), s16be flags,
      u8 low, u8 high
  other chunks (e.g. "DPPS", "TINY") are skipped
```

ByteRun1: control byte `c` (signed): `0..127` → copy `c+1` literal bytes;
`-1..-127` → repeat next byte `1-c` times; `-128` → no-op.

## Uses

- `PAL5.BBM` … `PALETTI*.BBM`: 8×8 dummy image, the CMAP is the game palette
  (one per landscape set). Their `CRNG` chunks drive the water and lava
  animation, see [terrain.md](terrain.md).
- `TEX5.LBM` … `TEXTUR_*.LBM`: 256×256 terrain texture atlases, one per
  landscape set (greenland, wasteland, winter, ...).
- `SETUP*.LBM`, `WORLD.LBM`, `MISSION/*.LBM`: 640×480 menu/loading/briefing
  backgrounds.
