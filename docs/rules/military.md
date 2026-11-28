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

## Military settings

Each player has seven settings (0..100) in the player block at +9974; the
military window moves each in steps:

| # | setting | default | step | use |
|---|---|---|---|---|
| 0 | recruits | 100 | 10 | share of the possible recruits that is recruited |
| 1 | defence strength | 50 | 25 | below 50: weak soldiers occupy and defend, else strong |
| 2 | defenders | 100 | 25 | chance (%) that a neighbour sends a defender |
| 3 | attackers | 50 | 25 | share of a building's soldiers (all but one) that may attack |
| 4 | inland | 10 | 10 | occupation of buildings far from the enemy |
| 5 | centre | 30 | 10 | occupation of buildings at middle distance |
| 6 | border | 100 | 10 | occupation of buildings near the enemy |

## Zones

A military building's zone comes from the nearest military building or
headquarters of another player (alliances do not count) on the same land
(the land region of the node), by the game's distance (the square root of
dx² + dy² on the plain coordinates, rounded down): under 18 away it is at the
border, under 24 in the centre, otherwise inland. The zone is checked
with the occupation.

## Occupation

A finished military building wants its capacity × the setting of its zone
/ 100 soldiers, at least one. They come from the nearest storehouse along
the roads that has any soldier: each missing soldier is a request in the
same table as the ware requests (priority 50, counted as coming at once). The game asks for privates when the
defence setting is below 50, generals otherwise; a storehouse without that
rank sends the next one it has (the next stronger for privates, the next
weaker for generals). The first soldier to arrive occupies the building, and
from then on it claims land with its radius (see
[territory.md](territory.md)).

With the promotion round (every 32 steps) the game checks occupation: a
building with more soldiers than it wants sends the extra ones (keeping
one) home to the storehouse, the strongest when the defence setting is
below 50, else the weakest; with too few it asks for more.

## Recruits and helpers

Every 240 steps (step + 1 ≡ 0 mod 240) each storehouse of a player:
- gets land / 200 / (the player's storehouses) new helpers, at least 1,
  but never more than 100 helpers in it;
- recruits: of min(beer, swords, shields, helpers) the recruits setting's
  share becomes privates, using up a beer, a sword, a shield and a helper
  each.

*In the port:*
- All of the above. "The same land" is the port's land region, worked out
  from the terrain.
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
  how many the building keeps). A building with nothing but generals inside
  asks for none.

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
  comes out: the weakest inside when the defence setting is below 50, else
  the strongest. Others wait their turn; a winning
  attacker takes on the next defender.
- **Meeting attackers:** once, when an attacker comes within 10 nodes of
  its target's flag, the target sends a soldier out to meet it, or else the
  first building of the defender in rings 2..11 around the target that can:
  a storehouse with soldiers, or a military building with at least two
  inside (one stays), each only if a roll of 0..100 does not exceed the
  defenders setting. The defence strength setting picks the weakest or the
  strongest. The attacker walks on; the interceptor follows it.
- **Meeting in the field:** a soldier out in the field without an
  opponent (an attacker, or an interceptor still after its attacker) looks
  at its node and the six around it, every node it walks onto, for an enemy
  soldier of the same kind. The two are paired: the one that looked stops,
  the one found walks onto its node, and they fight there (the one that
  walked in is side 0 and strikes first). Enemy attackers on their way meet each other the same
  way. After the fight a winning attacker walks on to its target, a winning
  interceptor goes home (as does one whose attacker is gone).
- **Capture:** with no defender left, the winner walks in through the door
  and the building is taken when it is inside: the building's roads go, its
  flag passes to the winner, and the winner's other attackers of it nearer
  than 6 nodes go in too while there is room (the others go home). A
  headquarters is destroyed instead.
- **Waiting at the flag:** an attacker stops on the node before its
  target's flag and steps on only when the flag is free (nobody fights
  there, no defender is out, no other soldier stands on it; a defender that
  won and waits there is fought). After 20 blocked steps it moves to
  another free node next to the flag.
- **One soldier a node:** soldiers out in the field (attackers,
  interceptors) do not step onto a node where another soldier stands,
  except their opponent's; they wait, and after 20 blocked steps take
  another way round the soldiers. *In the port* one blocked for 60 steps
  walks on anyway (never stuck for good).
- **A defender that wins** at its flag stays there while an attacker of its
  building is on the flag or next to it, and fights the next one with the
  hit points it has left; with none near it goes back in.
- **Going home:** a soldier goes back to the building it came from (a
  military building, or the headquarters); without one it is lost (see
  [figures.md](figures.md#going-home-and-lost-settlers)).
- **Land loss:** land is then recomputed. Buildings and flags (with their
  roads and wares) left on land their player lost are removed.
- **Reinforcements:** a building under attack keeps asking for soldiers.
  Its defenders that are outside still count as its own.

*The attack window's count* (also what the computer players go by): none
when the target stands farther from its land's border than its own radius
(rings from it to the first node with border edges, up to 19); otherwise
the sum over the player's occupied military buildings on the same land
within 42 (straight line, √(dx² + dy²) rounded down) with two or more
soldiers inside of (inside − 1) × the attackers setting / 100 ×
min(42, 55 − distance) / 42, kept to a byte.

*In the port:*
- An attack (`Attack` command; the attack window from an enemy building's
  window, or Alt+click in the app) takes soldiers from
  the player's occupied military buildings in rings 2..47 around the
  target, nearest first (the headquarters sends none). Each building gives
  (its soldiers − 1) × the attackers setting / 100, the strongest or the
  weakest first as the player chose. The soldiers walk off-road to the
  target's flag.
- With the game's animations loaded, a round lasts until the first of
  the two animations ends; the next round starts then and cuts the other
  short (the game's animation-end handler starts it). The first round is both getting ready; then the striker plays
  its blow and the other a dodge (after a miss, one of two at random), a
  block, or being hit. The hit starts late by the striker's hit delay, so it
  lands with the blow. Side 0 is the attacker, side 1 the defender.
- The animations come from a table of seven record indices per nation, rank
  and side: blow, hit delay, block, two dodges, being hit, ready.
  The table is imported from the player's S2.EXE
  ([../formats/exe_tables.md](../formats/exe_tables.md)).
- The sounds are 53 (blow) and 55 (being hit).
- A carrier does not step onto a node where two soldiers fight; one
  standing on it steps back the way it came, and goes on when the fight is
  over (the game's road figures make room the same way).
- Settlers walking off-road (to their work, back, or lost) do not step onto
  a node where soldiers fight; they wait (*in the port* at most 60 steps).
- An enemy carrier (or donkey) on a node a soldier walks onto, or where two
  soldiers start a fight, leaves its road and wanders off lost (its ware is
  lost); the road gets a new carrier.
- The loser falls with the game's death animation (record 805 as side 0,
  5566 as side 1: twelve pictures, ROM_BOBS 903..914, 10 pixels to its side,
  and its cry, sound 54), then leaves its remains on the node when nothing
  else is there (object 0xD7AF, map sprite 547), which fade away with the
  world sweep like a stump. The winner goes on at once.
- Rings are walked as the game does (from the corner r steps north-west,
  each node looked at before the next step); on a map small enough for a
  ring to come round again, a building counts once.
- Approximations: without animations one round every 16
  steps; meetings are looked for at every node a soldier walks onto (in
  the step after); an interceptor chases its
  attacker one node at a time, as in the game (the direction straight at it,
  else d+1, d+4, d+3, d+2, d+5), and with its attacker gone takes another
  free attacker within 8 nodes before it goes home; alliances (unlimited play's
  teams, a mission's alliance commands) count both ways.

## Burning

A destroyed building's node becomes a fire. Huts and mines get the small
fire, every other building the big one.

- Fire: object `0xDC05 | size << 8`; index bits 0–4 count down. Drawn as
  map archive sprite `2500 + 8 * size + frame` (8 animation frames).
- At 0 it turns into ashes, `0xE002 | size << 8`, drawn as
  `2524 + size`. These count down the same way and then disappear.
- Both count down in the world sweep, which takes one map row per step, so
  each count lasts 256 steps: about 1280 steps of fire and 512 of ashes.

## The catapult

A catapult (type 31, a helper inside, up to 4 stones) works like a
workshop: every cycle with a stone in store it looks at the first 5
finished, occupied military buildings within 12 nodes (ring search) and
picks one at random. One of the player's own: no shot this cycle. An
enemy's: a roll of 0..99 above 70 misses and the stone lands one node off
(direction 0..4). It uses the stone and plays its turning animation for the
direction it shoots (records 3206 + 30 × direction).

Where the stone lands, an enemy's finished, occupied military building loses
its weakest soldier and its owner gets a letter (495); with no soldier left
inside, the building is destroyed and the land recomputed.

The stone (updated every step): 22 steps while the catapult swings, then 48
in the air on a straight line from the catapult to the node, up to 50 pixels
high in the middle (50 − 50·(24 − t)²/576), then it lands. On empty ground it
stays as a stone (object 0xC803).

The direction it turns to comes from the plain node numbers (no wrapping):
dx = (2·x₂ + y₂ mod 2) − (2·x₁ + y₁ mod 2), dy = 2·(y₂ − y₁); with dx ≥ 0 it
is east if dx ≥ dy and −dx ≤ dy, north-east if dx ≥ dy otherwise, else
south-east; with dx < 0 west if −dx ≥ dy and dx ≤ dy, north-west if −dx ≥ dy
otherwise, else south-west.

Drawing (the game's): in the air the stone's shadow (map picture 3101) on
a straight line from 43 pixels above the catapult (a few pixels aside by the
way it turns: x −7, −7, −7, −7, −10, 3; y −37, −36, −36, −37, −37, −37,
then 6 up) to the target node, and the stone (3100) the height above it;
where it lands, four steps of dust (3102..3105).

## The headquarters' reserve

The headquarters (only it) keeps soldiers back to defend itself, per rank:
a byte each, the number wanted (high four bits, 0..15) and the number held
(low four bits).

- A new headquarters wants one soldier of each rank (the game's start
  values are 1, 1, 1, 1, 1); none are held.
- In the storehouse round (every 48 steps, with the taking out) a rank with
  fewer held than wanted takes one soldier of that rank out of the stock
  into the reserve.
- *More* (+) raises the wanted number up to 15. *Less* (−) lowers it; if
  more are then held than wanted, one goes back into the stock at once.
- Soldiers in the reserve are not in the stock: they are not sent to
  military buildings or on attacks. When the headquarters is attacked and
  its stock has no soldier left to come out, a reserve soldier defends it
  (the lowest rank first).
- The window: the storehouse window's third page (after wares and people)
  shows *Reserve* (272) and per rank its picture, less, held/wanted, more.

