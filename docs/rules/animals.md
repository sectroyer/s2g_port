# Animals

## Species

The game's species table has 56 bytes per species (28 words).

| word | meaning |
|---|---|
| 0 | can be hunted |
| 1 | moves on water only |
| 2 | moves on snow only |
| 3 | low byte unknown; high byte the animation divisor |
| 4 (dword) | walking sprites base |
| 6 (dword) | frames per direction |
| 8, 10 | standing: base and frames (same values) |
| 12 | dead animal sprite |
| 14 | shadow base |
| 16–26 (dwords) | shadow offset per direction |

Sprites are in the map archive (`MAP_<l>_Z.LST`) at `1600 + value`:

- walking: `1600 + base + frames * dir + frame`;
- shadow: `1600 + shadowBase + perDir[dir]`;
- dead: `1600 + dead`.

| species | animal (from the sprites) | hunted | base | frames | dead | shadow | shadow per dir |
|---|---|---|---|---|---|---|---|
| 0 | (moves on snow; sprite not checked yet) | no | 0 | 8 | 48 | 49 | — |
| 1 | rabbit | yes | 100 | 6 | 136 | 137 | — |
| 2 | fox | yes | 140 | 6 | 176 | 177 | — |
| 3 | stag | yes | 200 | 6 | 236 | 240 | 0–5 |
| 4 | roe deer | yes | 250 | 8 | 298 | 300 | 0–5 |
| 5 | (not placed by maps) | yes | 310 | 8 | 358 | 360 | 0–5 |
| 6 | duck (moves on water) | no | 370 | 1 | 370 | 376 | — |
| 7 | (not placed by maps) | no | 400 | 8 | 400 | 448 | 0,1,2,0,1,2 |
| 8 | sheep | yes | 460 | 2 | 472 | 473 | — |

## Placement

A map lists its animals after the 14 layers: 5-byte entries `u8 value,
u16 x, u16 y`, ending with a `0xFF` byte. Layer 6 holds the same values at
the nodes. The value is mapped to a species with `{0, 1, 3, 4, 5, 6, 8}`;
value 1 becomes species 1 or 2 at random.

## Wandering

When an animal has finished a step:

- If it is standing, it counts its pause down.
- With chance 1/8 it stands for 10–100 steps.
- Otherwise each neighbour is a candidate:
  - **Land animals:** the neighbour must be passable without a figure, flag or
    building. It is preferred if all six triangles around it are buildable
    land and it has no road; otherwise it is a fallback.
  - **Water animals:** neighbours with water all around.
  - **Snow animals:** neighbours with snow around.
- Preferred neighbours one direction left or right of the current heading
  (the direction of its last step)
  get 6 extra chances, and for deer one with a grown tree more (see
  below); one is picked at random. Fallbacks are used only if
  nothing is preferred.
- With no candidate at all, the animal disappears.
- An animal a hunter has chosen stands still.

## Spawning

Every 8 steps (step counter + 7 ≡ 0 mod 8) the game looks at the next
16×16 block of the map. Blocks run over an area of at least 256×256, and
blocks outside the map are skipped. If the block has more than 64 grown
trees and fewer than 4 huntable animals, a new animal appears at its first
tree. Its species is picked from `{1, 1, 2, 2, 3, 4, 8, 8}`.

## Hunter

Search kind 9: radius 21, 1 candidate, a living huntable animal that no
hunter is after. The hunter walks there off-road with 6 tries, the animal
going on as it likes. Arrived, he looks within 2 of him (search kind 8, the
same test) for such an animal; it becomes his. Without one he searches
again (kind 9) from where he stands while he has tries left, and walks
there; with none left he goes home empty-handed.

He then waits for his animal's next step: it stands still, and he shoots
it from where he is, facing it (the game's direction rule: with dx in half
nodes across, rows being offset by half a node, and dy twice the rows
down, east or west when |dy| ≤ |dx|, else the sloping direction on that side) (records 2453, 2884, 2895, 2937, 2948, 2959
by direction; 15 or 9 steps, with the shot's sound). When the shot is over
the animal lies dead (its dead sprite) and he walks to it, butchers it
(record 2906, 55 steps), and the animal is gone; he takes the meat home.

Animals' wandering gives a deer extra chances for a step onto a node with
a grown tree: 1 for the stag, 3 for the roe deer (byte 6 of the game's
species table).

*In the port* without the animations the shot takes 15 steps and the
butchering 55.
