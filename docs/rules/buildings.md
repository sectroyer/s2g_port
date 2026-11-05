# Buildings — partial

## Objects

Buildings occupy their node in the object layer as `0x4000 | building id`
(object class 0x40..0x7F); flags use `0x8000 | flag id`. Each building's flag
is on its south-east neighbour.

## Building types

32 types of 27 bytes (see [territory.md](territory.md) for the radii). Known
fields: byte 0 category (1 civil, 2 storage/harbour/headquarters, 3 military),
byte 1 graphics id, byte 3 worker job (255 = none), byte 4 product ware
(255 = none), byte 7 wait between work cycles in 48-step units, bytes 8–11
input wares (255 = none), bytes 12–15 how many of each input it stores,
bytes 16 and 17 the amounts of the two construction
materials, byte 18 territory radius, byte 19 view radius, byte 22 the size
(1 small, 2 medium, 3 mine, 4 large). Type 24 is the
headquarters.

## Placing a building

1. The node's building quality must fit the type's size (byte 22):
   small needs quality 2..4, medium 3..4, large exactly 4 (castle), mines
   exactly 5. The headquarters is placed by the game itself.
2. The building's flag is its south-east neighbour: an existing flag is
   used, otherwise one is placed there.
3. A building record is created for the flag and the node gets the building
   object; building quality is recomputed around it (node and six neighbours,
   twice).
4. A headquarters gets its starting stock: 24 ware and 15 job entries from a
   table in the game, each count multiplied by the start-goods factor (2 at the
   normal setting): for example 24 wood, 44 boards, 68 stones and 52 helpers.

Ware ids are the game's `NAMES.ENG` strings 0–30 (wood, boards, stones, ...),
building type t is string 50 + t, job ids are strings 120 + id (helper,
woodcutter, ..., builder 19, planer 20, geologist 21, soldier ranks 22–26,
scout 27, shipwright 28, donkey 29).

## The builder at work

On his site the builder moves every step while the site shows no
animation. The nation's building records (36 bytes per nation and type,
imported from S2.EXE) give six spots in front of the building: x offsets
at bytes 18–23, y offsets at 24–29 (pixels from the site's node, left to
right); byte 17 is the spot he goes to first. He walks a pixel at a time
towards his spot: east, south-east, south-west, west, north-west or
north-east by the signs of the distance left, as the game picks it, facing
that way when his spot changes. At the spot, while a material is being
built in, the site plays his work (the site's animation, every 2 steps):
the hammer from the left (3424) at spots 0 and 1, both hands (3386) at 2
and 3, the hammer from the right (3402) at 4 and 5. Then the next spot:
from 0 to 1, from 5 to 4, otherwise one either way (the game's random
numbers).

## The way in

Every building has one step of normal road (type 1) between its node and
its flag in the road layer: the game writes it for each building when it
is placed and when a game is set up (a single road step from the flag's
node), and clears it (type 0) when the building goes. It is drawn like any
road, so a path leads from the door to the flag. (Return to the Roots does
the same from the building's side.)

## Doors

A building's status bit 1 is its open door, drawn as picture 254 + 5·gfx
of the nation's archive over the building.

- A finished building opens it and sets bit 256 (it may be entered); it
  shuts it at once if it is a storehouse or a workshop without a worker, so
  a workshop keeps it open until its worker is in, a military building
  until its first soldier is.
- In the walking code a settler (kind 56) on a step north-west into a
  building with bit 256, from its flag, opens the door — every 5th step
  while 15..239 of the step's 256 are left; a step out (south-east) shuts
  it. Arriving inside shuts it.
- The step between a building and its flag ends at the building's door,
  not its node (the game's figure drawing): the door point is bytes 2..5 of
  the nation's building record (two s16, pixels from the node; the Roman
  woodcutter 8, 11). Going in, a settler walks from the flag to the door,
  where the step ends and he is inside; coming out he starts at the door.
  The same point is where a construction site's materials lie.
- *In the port* every settler on that step opens the door, going in or
  coming out, and is drawn in front of the building; inside (at the
  node) he is not drawn.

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

Per type, while finished:

- the mill (10), while it works: its sails turn (pictures gfx + 0..7, frame
  = step + building number);
- the harbour (23): an animated part (nation pictures gfx 50..57);
- the donkey breeder (8): one donkey for every 26 points of productivity (at
  most 3), map sprites 2180 + a 40-step frame sequence, at the nation's places;
- the pig farm (7): its pigs (see below);
- an occupied military building (25–28): a pennant for its zone (inland,
  centre, border: map 3150 + 4 × zone + frame, four frames) at the nation's
  place for the type, in the player's colour;
- production stopped: a sign (map 46) at the building records' bytes 30, 31.


- ruin: nation sprite 450 (shadow 451);
- construction site: nation sprite 455 (shadow 456) with the delivered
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

*In the port:* building records, headquarters at every start position with
the original starting stock, placing construction sites (size check, flag),
finished buildings and sites drawn with sprite and shadow. Construction
progress, workers, smoke and flags, and the footprint marks are still to do.

## Building-quality icons and road markers

The map archive (`MAP_<l>_Z.LST`) holds the icons shown while placing
buildings and roads:

| sprite | icon |
|---|---|
| 20–23, 40–46 | cursor markers (40–45 with the node's quality drawn in, 46 = nothing possible) |
| 50, 51, 52, 53, 54 | flag, hut, house, castle, mine |
| 55 | harbour |
| 59 | skull |
| 60 | road step: level |
| 61–63 | road step uphill: slight, medium, steep (green, yellow, red) |
| 64–66 | road step downhill: slight, medium, steep |
| 67 | back to the previous node |

In the port, build mode shows sprite `49 + quality` on every node of the
player's land.

