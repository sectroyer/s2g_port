# Buildings — partial

## Objects

Buildings occupy their node in the object layer as `0x4000 | building id`
(object class 0x40..0x7F); flags use `0x8000 | flag id`. Each building's flag
is on its south-east neighbour.

## Building types

32 types of 27 bytes (see [territory.md](territory.md) for the radii). Known
fields: byte 0 category (1 civil, 2 storage/harbour/headquarters, 3 military),
byte 1 graphics id, bytes 16 and 17 the amounts of the two construction
materials, byte 18 territory radius, byte 19 view radius. Type 24 is the
headquarters.

## Sprites

From the owner's nation archive, at `250 + 5 * gfx`:

| offset | sprite |
|---|---|
| +0 | finished building |
| +1 | its shadow |
| +2 | construction skeleton |
| +3 | skeleton shadow |
| +4 | extra (door) |

## Drawing by state

- ruin: map sprite 450;
- construction site: site sprite 455 (map archive) with the delivered
  materials stacked next to it (ware sprites 2200+); once work has started,
  the skeleton and then the building are drawn cut to the construction
  percentage (materials delivered against bytes 16/17 of the type, plus a
  work counter);
- finished: the building and its shadow, plus smoke (map sprites 740+,
  animated), production flags (700+), and for military buildings and the
  headquarters up to four soldier flags (3162+; the headquarters always shows
  four). Types 7, 8, 10, 23 and 31 have extra animations.

## Military footprint

A military building marks the nine nodes of its footprint with influence bit
0x80 (excluded from territory spreading), so they cannot be taken over; the
marks are removed with the building.

*In the port:* building records, headquarters at every start position, and
finished buildings drawn with sprite and shadow. Construction sites, the
other drawing details and the footprint marks are still to do.
