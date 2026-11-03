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
| +0 | has a chimney: smoke while it works |
| +2, +4 | smoke position |
| +6, +8 | door (where figures enter) |
| +10, +12 | soldier flag position |
| +14 | has a flag (harbours, the Africans' mines) |
| +16, +18 | flag position |

Smoke is map archive `700 + 8 * (building number & 3) + frame` (translucent
pictures, 4 styles × 8 frames), shown while the building is occupied and
producing. The flag is `740 + frame` in player colour.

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

## Promotion

- Every 48 steps an occupied military building's counter grows by its size
  (byte 22: 1 barracks/guardhouse, 2 watchtower, 4 fortress), up to 100.
- Every 32 steps, a building whose counter is past 20 resets it. If it has
  a gold coin, one soldier of every rank below general moves up one rank,
  checked from the top so nobody moves up twice, and the coin is used up.
- So a guardhouse can promote about every 1000 steps, a fortress about
  every 290.
- Coins come through the normal input requests (byte 8 = coins, byte 12 =
  how many the building keeps).

Soldiers inside a building are kept only as a count per rank, without hit
points, so a soldier who goes back in is healed.

## Attacks and fights

The game's rules:

- **Hit points:** rank job − 19, so a private has 3 and a general 7.
- **A blow:** the striker's value is `(job − 21) × 10 + 60` (70 for a
  private up to 110 for a general), and the other soldier's value is
  computed the same way.
  - Draw r in 0…130: if the striker's value ≤ r, the blow misses.
  - Otherwise draw r2 in 0…160: if the other's value > r2 the blow is
    blocked, else it hits and costs one hit point.
  - A private hits a private with chance 70/131 × 91/161 ≈ 0.30 per blow.
- **Turns:** attacker and defender strike in turn, round by round.
- **Defenders:** when an attacker reaches the building's flag, a defender
  comes out (the strongest inside). Others wait their turn; a winning
  attacker takes on the next defender.
- **Capture:** with no defender left, a military building changes owner:
  the winner goes in, the building's roads go, and its flag passes to the
  winner. A headquarters is destroyed instead.
- **Land loss:** land is then recomputed. Buildings and flags (with their
  roads and wares) left on land their player lost are removed.
- **Reinforcements:** a building under attack keeps asking for soldiers.
  Its defenders that are outside still count as its own.

*In the port:*
- An attack (`Attack` command; Alt+click in the app) takes soldiers,
  strongest first, from the player's headquarters and military buildings
  within 20 nodes of the target. Each military building keeps one.
  The soldiers walk off-road to the target's flag.
- With the game's animations loaded, a round lasts as long as its
  animations. The first round is both getting ready; then the striker plays
  its blow and the other a dodge (after a miss, one of two at random), a
  block, or being hit. The hit starts late by the striker's hit delay, so it
  lands with the blow. Side 0 is the attacker, side 1 the defender.
- The animations come from a table of seven record indices per nation, rank
  and side: blow, hit delay, block, two dodges, being hit, ready.
  Romans, rank 0: side 0 = 3639, 0, 5481, 5492, 5503, 615, 5370;
  side 1 = 3694, 0, 460, 471, 482, 631, 5420 (the rest are in
  `src/sim/game_attack.cpp`).
- The sounds are 53 (blow) and 55 (being hit).
- Approximations: the 20-node range; without animations one round every 16
  steps; attackers waiting their turn stand on the flag instead of next to
  it.

## Burning

A destroyed building's node becomes a fire. Huts and mines get the small
fire, every other building the big one.

- Fire: object `0xDC05 | size << 8`; index bits 0–4 count down. Drawn as
  map archive sprite `2500 + 8 * size + frame` (8 animation frames).
- At 0 it turns into ashes, `0xE002 | size << 8`, drawn as
  `2524 + size`. These count down the same way and then disappear.
- Both count down in the world sweep, which takes one map row per step, so
  each count lasts 256 steps: about 1280 steps of fire and 512 of ashes.

Still to do:
- the original's order of territory sources (building field +26);
- destroying objects on land that is lost;
- fight animations;
- the original attack range and who may be sent;
- the player's military settings (occupation per border zone, sending
  the strongest or the weakest).
