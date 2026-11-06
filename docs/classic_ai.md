# The game's computer player

The port has two computer players: its own simple one
([computer_player.md](computer_player.md)) and this one, which follows the
game's rules (`Game::startClassicAi`). The app uses it for every computer
player; `--simple-ai` switches back to the port's own. Over 60000 steps on
Europe it reaches 45 buildings and 1349 nodes of land (the simple one 11
and 632). It lives
inside the simulation, uses the game's random numbers, and is saved with
the game.

## Timing

- Every 10 steps (step ≡ player mod 10) a player's computer player runs:
  new jobs start, then **one** job of the round-robin list goes on, then
  finished jobs are removed.
- Its planners run only when also step ≡ player mod 8, i.e. **every 40
  steps**; all their periods below count these runs.
- The planners' view of the map (cells of 8×8 nodes) is refreshed 4 cells
  per game step.

## Difficulty tables

Four tables of 179 words (imported from the player's S2.EXE, see
[formats/exe_tables.md](formats/exe_tables.md)) hold every period, threshold and chance; "P(n)" below is the word at
byte offset n. The table comes from the player's leader (one of 12
characters, each with a portrait and a nation): leaders 0..11 play with
tables 0, 2, 1, 0, 3, 1, 1, 0, 2, 3, 2, 0. Missions name the leader of each
computer player (`GLOBAL_ADD_COMPUTER_PLAYER player, leader`); in unlimited
play each player's leader is chosen on the setup screen.

## Jobs

A job is a small plan with a parent and children; a finished child tells
the part that asked for it whether it succeeded (100) or not. At most 300
jobs exist; the lists of new jobs, round-robin jobs and jobs to remove hold
50, 100 and 50.

| job | does |
|---|---|
| wait | succeeds on its first turn |
| site | spiral search (the centre, then rings 1..11, P(0) = 10 nodes per turn) for a node where the building fits; then asks *connect* for its flag |
| connect | from a (planned) flag, a search of P(4) = 24 steps for the flag scoring best on 1000 − 2·steps − road cost to a warehouse (limit 200); building it: walk back, a flag every P(6) = 3 nodes, a road per segment |
| shortcut | a road between two flags of mine (a search limited to my land); it always reports failure, as the game's does |
| place | a *site* and a *wait*; when both succeed, placing builds the site and its roads |
| build | a *place* for building type T near a node; up to 5 tries when placing fails |
| expand | towards a target node: the best-connected flag of mine near it, the last node of my land on the way, a military building there (barracks 26% of the time when enemy strength within 30 is at most 8; else watchtower about 21%, guardhouse otherwise); repeats until the target is mine |
| target | picks a target for *expand*: a free buildable node next to my land (up to 20 candidates at least 4 apart, one at random), or the richest gold, iron or coal cell nearby |
| programme | a chain of building orders (below) |

The site test: my land; military buildings not within 4 of another
military building of mine (or any finished one) or a headquarters, barracks
and guardhouses not within P(2) = 5 of any military building; the building
quality for its size (mines need ≥ P(8) = 12 of their resource within 2);
farms keep 3 nodes free; same-type spacing (woodcutter 4, quarry 4, fisher
6, farm 6, mines 3); and nothing but military buildings, storehouses and
catapults within 3 of a farm.

## Planners

- **Expansion**: every P(164) runs a *target* around the headquarters;
  every P(168) runs (P(170) with 5 or more warehouses) around the next
  warehouse (radius P(172)); every P(178) runs a gold/iron/coal *target*
  chosen with chances P(180), P(182), P(184).
- **Roads**: every 3rd run the next flag of mine: an exhausted building is
  pulled down (mines are rebuilt nearby, a spent fisher may ask for food); a
  woodcutter at ≤ 30% productivity with no trees within 6 and no forester
  within 8 is pulled down; a lone flag with fewer than 2 roads goes; a flag
  far from any warehouse by road gets a *connect*; where the road trip is
  much longer than the distance, a *shortcut*.
- **Storehouses**: every 5th run, with fewer than 2 storehouse sites, the
  next cell of my land with ≥ 40% buildable land and a flag within 5 gets a
  storehouse unless one is near (P(174)); rich cells may also get a sawmill,
  woodcutters and a forester.
- **Economy**: each run looks at up to 128 cells of my land and starts at
  most one programme or building, by fixed rules on the cell (trees, stones,
  gold, iron, coal, granite, fish, farmland) and on the stock manager's
  requests.
- **Stock manager** (every P(22) = 5 runs): on the first run it sets the
  distribution, tool and military settings from the table. Then for the next
  warehouse: much gold → mint (and coal mine), much iron ore → smelter and
  armory or metalworks, much wood → sawmill, much flour → bakery and well,
  much grain → mill. It keeps up to 10 requests per kind of programme (wood,
  stone, weapons, tools, gold, food, beer, coal, donkeys), with timers and
  cooldowns, from building counts against the land size.
- **Attacks**: every P(260) runs the best enemy military building at the
  border (by the value of the enemy buildings around it) that the available
  soldiers can take; every P(306) runs maybe an enemy headquarters.
- **Defence**: towers, fortresses and catapults near valuable buildings.
- **Military settings**: every 120 runs one of three sets from the table;
  now and then (600..1800 runs) a short spell with very low settings, then
  the set again.

Building programmes (each step waits for the building before the next):
wood (sawmill, 2 woodcutters, a forester if none within 12), stone (quarry,
or granite mine and a food request), weapons (iron mine, smelter, armory,
coal mine, maybe a guardhouse, a beer request), tools (iron mine, smelter,
metalworks, coal mine), gold (gold mine, mint, coal mine, maybe guards),
food (farm, mill, bakery, well; or farm, pig farm, slaughterhouse; or a
fisher), beer (farm, brewery, farm, well), coal (coal mine), donkeys (donkey
breeder, farms, well). A failed step hands the programme back as a request.

## Tools

Every 480 steps (step + 7 ≡ 0 mod 480) the game sets a computer player's
tool weights from what is missing: for each tool, the buildings (finished or
under construction; not storehouses or military buildings) whose worker
needs it, less the workers of that job and the tools in stock. The weights
are the shortages scaled so the largest is 100; without any shortage they
stay. *In the port* a worker counts when it is in a storehouse or at home
in (or working for) its building.

## In the port

*Approximations:*
- The "same land" checks use the port's land regions (worked out from the
  terrain, as the game's region layer); a mission's barriers keep it from
  building military buildings near the marked places.
- A building counts as working when finished and occupied (military), with
  its worker or productive (others), or always (storehouses).
- Roads, flags and placement go through the port's road network, so nodes
  with trees or stones are avoided by the searches (the game keeps them in
  the quality layer).
- Enemy strength counts buildings by distance rather than by a walk.
- Its road searches avoid every object, decorations too (allowing removable
  decorations, as players' roads do, made it play clearly worse).
- Attacks use the port's count of available soldiers; the bonus for a
  building the attacker once owned is not used; alliances count both ways.

The game's oddities are kept: the shortcut job always reports failure, and
the "already planned" check matches placement jobs of *other* buildings.

*Known weakness:* on land crowded with trees and decorations (Europe's
first land), some games stall at the start: its early foresters fill the
few free places, a military building may not stand within 4 of the
headquarters, and the sites that are left cannot be connected by its road
search (which avoids every object), so it never expands. About one game in
six on Europe does this (by the random sequence).
