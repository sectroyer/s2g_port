# Saved games (the port's own format)

The port saves the complete simulation state in its own format, not the
original game's. Writing and loading use the same code (`serialize` in each
class), so every field is written and read in the same order.

```
u32 magic   0x53325053
u32 version 19
the state, little-endian, no padding:
  world:     width, height, landscape, then every layer (u32 length + bytes):
             altitude, terrain up/down, roads, quality, shading, owner,
             influence, resources, objects (u16 each), start positions
  network:   flags, roads (every field, with their ware slots and nodes)
  figures:   the shared walking-speed rotation, every figure
  rng, step counter, pending commands (step, kind, fields),
  headquarters, buildings, wares, ware requests, the players' nations,
  the world sweep and spawner counters, the mission state, the allowed
  buildings, the geologists' finds, the players' economy settings, the
  statistics, the objective and winner, the classic computer players,
  harbours, ships, the ships built per player, the people harbours sent for
```

The version goes up whenever a field is added, always at the end of its
record. Saves from version 10 on still load: a field added later (11 ships
and harbours, 12 stopped production, 13 storehouse settings, 14 the
emergency programme, 15 catapult stones, 16 alliances, 17 the headquarters' reserve, 18 the builders' places, 19 the order buildings claim land, 21 a mission's alliances and barriers, 22 its sprite set and headquarters pictures, 23 a soldier's home building, 24 a military building's record owner, 25 its military record, 26 a soldier's blocked steps, 27 who built a building, 28 people in the request table, 29 roads asking for carriers, 30 free places in the request table) is then left at its default.
Saves before version 20 get their border bits worked out again on loading
(they lacked the bits kept on an edge's other end).
Other versions are refused.
The seas (which water node belongs to which sea) are not saved: they come
from the terrain and are worked out again after loading.

Containers are written as a u32 count followed by the elements; optional
values as a bool followed by the value.

A loaded game is the same game: it has the same state hash, and goes on
exactly as the saved one would have.

In the app: F5 saves to `quicksave.s2s` in the user's data folder, F9 loads
it. Next to it, `quicksave.s2s.map` holds the path of the map the game was
started on, so the menu's "load" can set that map up first.

The options' save and load open ten slots, `save01.s2s` .. `save10.s2s` in
the same folder; next to each save `.map` holds the map path and `.info` the
line the slot shows (the map's title and the game time, about 8 steps a
second), and `.view` the map's display switches (lines `sites`, `names`, `status`
with 0 or 1: the construction aid, the houses' names and status, as the
game keeps its window's state with a save), and `.post` the letters in the post: first `unread 1` if there
are letters not read yet (the pigeon on the bar), then oldest first, one a line:
kind, player, ship (or a find's resource, −1), x, y, building type (−1),
the step it came (a save without it loads with an empty post). `--save FILE` writes the game after `--ticks`, `--load FILE` starts from
a saved game.

What is not saved:
- the port's own simple computer players' timers, which start afresh;
- the camera;
- open windows.
