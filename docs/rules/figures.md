# Figures (settlers) — partial

## Simulation scheduler

Every simulation step the game advances a cycle counter (modulo 11520) and
runs its subsystems on fixed periods:

| period (steps) | work |
|---|---|
| 1 | every figure (walking, decisions, work) |
| 2 | buildings |
| 16, 240 | job/production bookkeeping |
| 48 (extra flag every 960) | buildings |
| 32, 80, 100, 400, 500 | other subsystems (to be identified) |
| 180, 720, 2880, 11520 | statistics samples |

## Figure records

18 bytes each. Byte 0: bits 0–2 player (7 = special figures such as ships),
bits 3–5 class, bit 6 walking. The figure's node is kept in words 2 and 4
(chained through word 4 when it is inside something). Byte 7 is the distance
left of the current step, the low 5 bits of byte 8 its speed, the top 3 bits
of byte 8 the walking direction.

## Walking

Starting a step to the next node: the figure moves into that node's figure
list, `distance = 256 - speed`. Every simulation step `distance -= speed`
(clamped at 0); at 0 the walking bit clears and the figure decides again.
The speed comes from the altitude change of the step (`to - from`, low 7
bits), taking the next value of a shared 4-entry rotation:

| step | speeds |
|---|---|
| uphill (more than +1) | 6, 7, 9, 10 |
| level | 13, 14, 15, 16 |
| downhill (less than -1) | 21, 22, 23, 24 |

So a level step takes about 17 simulation steps (about 2 seconds).

## Drawing

A walking figure is drawn between the previous node and its node by the
step's progress, as a body plus an overlay from a figure set (`JOBS.BOB` for
settlers by job, `CARRIER.BOB` for carriers with a ware):

- body index `frame + 8 * dir + 48 * variant`;
- link index `dir + 6 * variant + 12 * frame + 96 * item` (item = job or
  carried ware) gives the overlay picture (from overlay blob `dir`) and its
  y offset.

## Carriers

Building a road requests a carrier: a helper leaves the player's
headquarters, walks along the road network to the new road and waits in its
middle.

*In the port:* walking with the original speeds, carriers sent to new roads
and drawn as body and overlay. Carrying wares, other jobs and the other
scheduler periods are still to do.
