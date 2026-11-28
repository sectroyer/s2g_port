# Ships and harbours

How sea transport works in the game, as implemented in `src/sim/game_ships.cpp`
(and the shipyard's ship mode in `game_production.cpp`).

## Seas and harbour sites

- A **sea node** is a node whose six triangles are all water. Connected sea
  nodes form a **sea**; every sea gets a number when the game starts (and
  again after loading — seas are not saved).
- **Harbour sites** are marked by the map (bit 0x40 of the upper triangle's
  terrain byte). Only the seafaring missions (203, 205, 207 in this install)
  have them. A harbour (type 23) may only be built on a site with castle
  quality; the building-quality overlay shows the harbour icon (map sprite 55)
  there.
- A finished harbour gets a **harbour record**: for each of the six nodes
  around it, the sea that touches it (0xFF none). Ships land at the first of
  those nodes on their sea that has no flag (the **landing node**).

## Nothing is routed over the sea

No ware or person is ever carried across the sea by the road network. It all
goes through stock and demand:

1. A ware request that no storehouse reachable by road can serve, and whose
   island has a harbour reachable by road, is noted at that harbour: its
   **ware demand** goes up by one (once per request). The same holds for
   people: workers, builders, soldiers (one soldier counts for all five ranks)
   and helpers for roads without a carrier. People demand is counted afresh
   every 16 steps.
2. Every 100 steps (`(step + 1) % 100 == 0`), for a player with at least two
   harbours, each harbour looks at its demand. A ware (or job) that no other
   harbour on a shared sea has in stock, with more demand than already sent
   for, is **sent for**: the harbour makes its own request. A harbour's own
   request that cannot be served moves on to the next harbour (by record
   order, same player, shared sea); so it goes from island to island until
   one has the ware, which is then carried by road into that island's
   harbour. A request sent for something no longer wanted is dropped.
   Every harbour's **waiting age** goes up by 1 (at most 250).
3. Ships carry what harbours have to the harbours that want it (below).
4. The original request is still open; once the ware lies in its island's
   harbour, the next request round finds it there and it goes by road like
   any stock.

## Ships

- A ship sails one edge in **16 steps**, on a shortest way over nodes of its
  own sea (only the start and the end may be off it; ties broken at random).
  Players 0 and 1 see 3 nodes around a sailing ship.
- A ship carries at most **40** wares and people together.
- A ship without a harbour looks for one on its sea every 120 steps. At a
  harbour it decides every 30 steps (shifted by its number) what to do: it
  scores every pair of the player's harbours on its sea:

  score(i, j) = Σ ware weight × (min(stock i, demand j) + min(stock j, demand i))
              + Σ job weight × (the same for people)
              + age of j (when the sum is not 0) + 1000 if j has an expedition ready

  and takes the best pair (an expedition ready at any harbour scores 1000
  too). If the best pair starts at its harbour it loads there for the other;
  otherwise it first sails to the pair's other harbour.
- **Loading**: each ware in the destination's share of all the player's
  harbours' demand, keeping what the source's own island waits for; people
  as far as the destination wants them. Both harbours' ages become 0.
- **Unloading**: everything goes into the destination harbour's stock at once.
- A ship with nothing to do moves off the landing node to a free sea node
  within 10.

## Shipyards

A shipyard builds boats (for sea routes) or, switched to ship mode in its
window, ships:

- It looks for a **ship site** within 8 nodes (up to 5 candidates, one picked
  at random): a node that is not all water, passable, without flag, road or
  object, next to a sea node. With none in reach it goes back to boats and the
  player is told (text 483).
- Each cycle the shipwright takes one board to the site. The first trip lays
  the hull (map object class 0xE4), the next twelve build it up: stage a = 0..2,
  b = 0..3; drawn as BOOT_Z.LST 24, 26, 28 with their shadows. After the 13th
  board the hull is gone and the ship is there (text 484).
- In ship mode the shipyard makes no boats.

## Expeditions

- The harbour's expedition button prepares one: 4 boards, 6 stones and a
  builder, taken from its stock as they come in (what it lacks it sends for).
  While one is prepared the button is disabled (grey): it cannot be called
  off from the harbour.
- A ship at a harbour with a ready expedition takes it on board and becomes an
  **expedition ship** (text 490). With no harbour site in
  any direction the expedition is called off and its things go back into the
  stock.
- **Ways**: one cursor goes round the rings 3..129 around the ship (each
  ring started one step north-west of the last). The cursor wraps round the
  map, but while it is across an edge (in x or in y) it looks at nothing,
  so no way leads across the map's edge. The side of
  a ring walked in direction k is way k. Each node is looked at before the
  step along the side. A harbour site that is nobody's, has castle quality
  and has a node of the ship's sea on its ring 2 (the first going round, on
  side m) gives the way a target: the site's neighbour towards m + 4, where
  the ship sails. A later site on the same side of the same ring replaces
  it; on later rings a way with a target is passed over. After a find the
  cursor is left beside the site (one step towards m + 4, then one towards
  m + 3), which shifts the nodes looked at after it, as in the game.
- On arrival players 0 and 1 see 6 nodes around it (text 491) and the ways are
  looked for again. If the ship lies on nobody's land next to a free harbour
  site, a **colony** may be founded: the site and its neighbours become the
  player's, a harbour construction site is placed with the ship's boards and
  stones, and its builder goes ashore and starts. While built, the site holds
  the land right around it.
- Stopping it (the ship register's io195) makes it a trade ship again: it
  sails to the next harbour, where it unloads.

## The ship register

The ship register (window 187, 252×238) shows the player's ships one at a
time. It opens from the main selection at the first ship, and with a click
on the map at a ship: when there is no building on the node clicked, the
game looks for one of the player's ships on it, then on its neighbours west,
north-west, north-east, east, south-east and south-west.

- The help (io207) at (18, h − 48) 30×32; first, previous, next, last
  (io084..087, 528..531) from (55, 194) 28×24, 28 apart; go to the ship
  (io089, 532) at (171, 194).
- The ship's own button at (199, 194): a trade ship's target harbour (io160,
  534: the view goes to it), an expedition ship's stop (io195, 552).
- The panel (11, 21) 230×162 is the parchment `iobob_00`. On it, in colour 26:
  the ship's name at (30, 21), NAMES.ENG 200 + the ship's record (Neptun,
  Mars, …; from the 40th ship "Neptun 2", …), and "n/total" at (180, 21);
  the ship (BOOT_Z.LST 12) at (126, 97); its cargo one by one, the wares
  first (their small map pictures, 2200 + graphic) from (40, 108), then the
  people in the inventory's order standing (their walking figure facing
  south-east, a donkey map picture 2016) from (50, 115), 10 apart and 16 to a
  row, rows 14 apart. Without ships: 533 "no ships".
- While an expedition waits for orders: the ways it can sail, 18×18 buttons
  around (60, 81) — north io167 (60, 61), north-east io168 (80, 70),
  south-east io163 (80, 90), south io164 (60, 100), south-west io165 (40, 90),
  north-west io166 (40, 70), tooltips 536, 538, 539, 541, 540, 537 — and,
  where a colony can be founded, io169 (542) at (60, 81).
