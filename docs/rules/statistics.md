# Statistics

The game samples each player's statistics at four time scales and keeps
the newest 40 samples of each (older ones move back one place):

| scale | every | 40 samples cover |
|---|---|---|
| 0 | 180 steps | about 15 minutes |
| 1 | 720 steps | about 1 hour |
| 2 | 2880 steps | about 4 hours |
| 3 | 11520 steps | about 16 hours |

A sample is 60 bytes:

| offset | contents |
|---|---|
| 0 | 14 × u16: wares made, by transport group (see [economy.md](economy.md)) |
| 28 | land: nodes owned |
| 32 | buildings |
| 36 | inhabitants: everyone of the player, inside buildings or out |
| 40 | merchandise: wares the player has |
| 44 | military strength: soldiers weighted by rank (private 1 … general 5) |
| 48 | gold: coins ever had (the start stock and every coin made) |
| 52 | productivity: see below |
| 56 | enemy soldiers defeated |

At scale 0 the wares made are those made since the last sample; each
coarser scale adds up the latest four samples of the finer one.

## Productivity

Every working building (category 1) counts its 48-step rounds: +1 when it
puts a product out, +2 while it waits between cycles, +2 when it starts
work. Every 960 steps (step + 2 ≡ 0 mod 960) its productivity becomes
(3 × count + 2 × productivity) / 3, 100 from 97 up, and the count starts
again. A building working all the time reaches 100.

The statistic averages the productivity of these building types, over the
types the player has: woodcutter 0, quarry 2, fisher 3, ... (types 0, 2, 3,
4, 5, 10, 11, 30, 6, 7, 9, 13, 14, 15, 17, 16, 18, 19, 20, 21).

## In the port

All of the above; samples are taken for players with at least one
building, from the first step on. The game keeps running counters for most
values; the port counts them from the game state when it takes a sample
(the same totals). The statistics window (T) shows one statistic over one
time span, a line per player in the player's colour, with the game's icons
(IO.DAT 167–173 and 217). The productivity of a building type is the game's: its buildings that are
not construction sites are taken in the order of their records, the first
one's productivity as it is and then each next one as (its productivity +
the value so far) / 2, for the types the game's building table gives a
productivity (all of the window's but the shipyard, which shows 0). The
statistic is the mean over the window's 20 types of which the player has
buildings. The game works these out every 400 steps (step counter + 1 a
multiple of 400) and keeps them in the player block (+9942); the window and
the statistics show the kept values (in the port too, loaded from an
original save's player blocks).

The general statistics window is the game's (title 185, 252 × 336): the
players' portraits along the top (33 × 46 from y 21, centred; the leader's
picture, small marks of its allies' colours in the corner, under it a strip
of the player's colour with "#1", "Comp" or "---" for a player that is
out), the graph at (11, 84), the eight statistic buttons at (18 + 27 i,
250) 26 × 30 (io149..155, io199; texts 520..527), the four time spans at
(51 + 45 i, 288) 43 × 28 (texts 310..313) and the help button at (18, 288).

The graph (230 × 162) is drawn on the parchment `iobob_00`, in colour 26
and the window font (font11): the statistic's name centred at y 20; the
time axis from (25, 120) to (203, 120) and the value axis from (203, 123)
up to (203, 40) with ticks (200..203) at y 40 and 80; the time labels per
span (−15 … 0 in steps of 3, −60 … 0 by 10, −240 … 0 by 60, −960 … 0 by
240) centred at 25 + i · 178 / (n − 1), y 124, each but the last with a tick
at y 121..122; the largest value of all players' 40 samples (100 for
productivity) right-aligned at 203 − 4, y 38. Each player's line is two
pixels thick in colour 128 + 4 · player: sample k (0 the newest) at
x = 25 + 4.56 · (39 − k), y = 118 − 80 · value / largest.

The ware statistics window is the game's too (title 178, 252 × 310): the
graph at (11, 24), the 14 transport groups in two rows of seven at (18 +
31 i, 193 + 35 row) 30 × 30 (each group's picture, NAMES 180 + group, a
4-pixel strip of its line colour above it: 128, 4, 58, 45, 109, 141, 121,
61, 27, 138, 41, 105, 143, 96), "Deselect all" (io088, 146) at (50, 264),
the time spans at (82 + 38 i, 264) 36 × 28 and the help button at (18,
262).
