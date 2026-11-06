# Animations (ROM_ANIM.DAT)

`DATA/ANIMDAT/ROM_ANIM.DAT` holds the work, fight and building animations,
shared by all nations.

```
u16 magic  'wR' (0x77 0x52)
u16 ×10    header values (big-endian: 25, 25, 0, 0, 25, 0, 0, 48, 0, 0)
record[n]  6 bytes each, n = (size − 22) / 6 = 6397
```

The game numbers the records from byte 4 of the file (as if the header
were three records): its record numbers — the start records below and in
its tables, and the jump targets — are each record's place after the
header plus 3. Read that way every animation starts right after an end
record, and its last jump lands on its end.

A record:

| byte | meaning |
|---|---|
| 0 | frames: 1 = draw the figure's own walking picture, 0 = a picture of the animation |
| 1–2 | value (u16 little-endian) |
| 3, 4 | x, y offset (signed), for frames |
| 5 | command |

| command | meaning |
|---|---|
| 0xFF | frame: value = picture in `CBOB/ROM_BOBS.LST` (0xFFFF: nothing shown); walking frames: direction in the high byte |
| 0 | jump: remember this record, continue at record `value` |
| 1 | end of the animation |
| 2 | back: continue after the remembered jump |
| 3 | change the object worked on: `value − 1` |
| 4 | play sound effect `value` (`SOUND.LST` item `value + 50`) |

## Playing

An animation is started at a record index and advances once per step:
- the position moves to the next record;
- jumps, backs, object changes and sounds are taken on the way, without
  using up a step;
- it stops at the next frame, which is shown, or at an end.

A row of jumps to the same record repeats the code there that many times.
For example the woodcutter's swing is jumped to nine times.

## Where animations start

| work | record |
|---|---|
| woodcutter felling | 89 |
| stonemason | 178 |
| forester planting | 211 |
| sowing | 743 |
| harvesting | 895 |
| fisher, by the direction it faces | 2701, 2762, 2823, 2518, 2579, 2640 (directions 0–5) |
| hunter shooting, by the direction he faces | 2453, 2884, 2895, 2937, 2948, 2959 (directions 0–5) |
| hunter butchering | 2906 |
| planer | 3110 |
| geologist | 3507 |

Fights use a table of record indices by nation, rank and side (see
[../rules/military.md](../rules/military.md)).

**Buildings** at work play an animation from a table per nation (64 bytes:
32 u16, one per building type, 0xFFFF = none). It starts when a workshop,
mine or well begins a cycle, advances every 2 steps instead of every step,
and is drawn over the building at the building's node plus the frame's
offset. The table is imported from the player's S2.EXE
([exe_tables.md](exe_tables.md)).

**Woodcutter** (89): steps up to the tree (walking frames), swings nine times
(pictures 27–31, sound 3 each time), the tree falls (sound 35, object
changes 0–3 = falling stages), the woodcutter steps back, and object change
4 turns the tree into a stump. 96 steps in all.

## Object changes on trees

A change `n` on a tree sets its falling stage `n` (index bits 4–5 = n, bit 3
set). Change 4 turns it into a stump: object `0xD79F`.

Class 0x14 objects (types 0xD4–0xD7), which no map contains, are such
short-lived things. The world sweep (one row per step) changes them on every
pass:
- if bits 7–9 of the word are set, it subtracts 0x80;
- otherwise index 47 becomes `0xD7B0`;
- otherwise the object goes away.

A stump therefore lasts seven passes. They are drawn as map archive
`500 + (index & 0x7F)`.
