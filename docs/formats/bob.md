# BOB figure sets — verified (layout), partial (link index semantics)

Files: `DATA/BOBS/CARRIER.BOB`, `CARRIER2.BOB` (carriers with wares), `JOBS.BOB`
(working settlers). A figure frame is composed of a **body** image plus an
**overlay** image (carried ware, tool, head...). All images are 32 pixels wide
and use the player-color row encoding from [bitmaps.md](bitmaps.md).

## Layout

```
u16  magic = 0x01F6

-- bodies --
u16  0x01F5
u16  size
u8   bodyData[size]          shared pool of encoded rows
pic[96]                      body pictures
    u16  0x01F4
    u8   height
    u16  rowStart[height]    offsets into bodyData
    u8   ny                  vertical hotspot

-- overlays --
blob[6]                      one row pool per walking direction
    u16  0x01F5
    u16  size
    u8   overlayData[size]
u16  overlayCount
pic[overlayCount]            same structure as body pictures

-- links --
u16  linkCount
link[linkCount]
    u16  overlayIndex        index into the overlay pictures
    s16  yOffset             overlay y offset (0, 1 or -1)
```

## Notes

- Rows are decoded with width 32; there is no row terminator. Different
  pictures share rows (identical rows are stored once).
- The horizontal hotspot is fixed (16, center of the 32-px cell); `ny` is the
  vertical hotspot.
- An overlay picture's `rowStart` values index into overlay blob
  `linkIndex % 6`, i.e. the direction is the lowest digit of the link index.
  Every overlay picture referenced by a link decodes cleanly only in that blob.
- Body pictures: 96 = 2 body variants × 6 directions × 8 animation frames,
  indexed `(variant * 6 + direction) * 8 + frame` (confirmed visually from the
  exported sheets: each run of 8 is one walk cycle in one direction).
- Overlays are heads, arms and carried items drawn over the body.
- Link table: carriers have 3264 = 34 × 96 links (one block of 96 per carried
  ware), `JOBS.BOB` has 8928 = 93 × 96 (one block per job/nation figure).
  Link index = `dir + 6 * variant + 12 * frame + 96 * item`; body index =
  `frame + 8 * dir + 48 * variant`. The link's second word is a signed y offset
  for the overlay (observed 0, 1, -1).
