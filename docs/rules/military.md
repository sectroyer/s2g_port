# Military

## Military buildings

Category 3 of the building table: barracks (25), guardhouse (26),
watchtower (27), fortress (28).

| type | size (byte 22) | soldiers (byte 21) | territory radius (byte 18) | view radius (byte 19) | coins stored (byte 12) |
|---|---|---|---|---|---|
| 25 barracks | 1 small | 2 | 9 | 11 | 1 |
| 26 guardhouse | 1 small | 3 | 10 | 12 | 2 |
| 27 watchtower | 2 medium | 6 | 11 | 13 | 4 |
| 28 fortress | 4 large | 9 | 12 | 14 | 6 |

Byte 3 is job 22 (private), byte 8 their input ware, gold coins (15).
Coins are used to promote soldiers.

## Soldiers

Jobs 22–26 are the five ranks: private, private first class, sergeant,
officer, general. Each nation draws them with its own figure blocks (see
[figures.md](figures.md)).

## Soldier flags

An occupied military building shows one flag per soldier inside, at most
four; the headquarters always shows four.

- Sprite: map archive `3162 + frame`, in player colour. Frame =
  `(animation counter + n) & 7`, where n starts per building and grows by
  3 per flag.
- The flags hang 3 pixels apart, starting at the building's flag position
  minus 2 in y.
- The position is per nation and type, in a table of 36-byte entries
  (1152 bytes per nation). Offsets are relative to the building's node:

| offset | meaning |
|---|---|
| +0 | has a production flag |
| +2, +4 | production flag position |
| +6, +8 | door (where figures enter) |
| +10, +12 | soldier flag position |
| +14 | has smoke |
| +16, +18 | smoke position |

## Occupation

A finished military building asks for soldiers up to its capacity. They
come from the nearest storehouse along the roads. The first soldier to
arrive occupies the building, and from then on it claims land with its
radius (see [territory.md](territory.md)).

*In the port:*
- Soldiers are sent from the nearest storehouse with soldiers, lowest rank
  first; the original has a player setting for this.
- Land is recomputed from the headquarters, harbours and every occupied
  military building, in building order.

Still to do:
- the original's order of territory sources (building field +26);
- destroying objects on land that is lost;
- promotion with coins;
- attacks and fights.
