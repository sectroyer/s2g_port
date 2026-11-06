# Computer player

The port's own opponent (`src/sim/ai.h`). It is not the original game's
computer player, which is not reproduced yet.

It plays through the same commands as a human, looks only at the game
state, and keeps no randomness of its own, so games stay deterministic.

## Each round (every 64 steps, offset per player)

1. **Attack**, at most every 1500 steps: if its military buildings have at
   least 4 soldiers to spare, the first enemy military building or
   headquarters within attack range of one of them is attacked with 4.
2. **Build**, with at most 2 construction sites at a time: the first entry
   of its plan it has fewer of than wanted, if its storehouses hold the
   boards and stones for it.

The plan: woodcutter, quarry, guardhouse, a second woodcutter, forester,
sawmill, barracks, fisher, hunter, well, farm, mill, bakery, more
guardhouses, woodcutters, foresters and quarries, then slaughterhouse, pig
farm, the four mines, smelter, mint, armory, metalworks, watchtowers, a
fortress, and more of the basics.

## Where to build

Every node of its land where the building fits gets a score, and the best
one that can be connected by road from one of its flags (at most 10 nodes
away) is taken; the road is built right after.

- **Military buildings:** only near the border (a node 3 steps away is not
  its land), at least 6 nodes from its other military buildings; further
  from its storehouses is better.
- **Others:** closer to a storehouse is better, and:
  - woodcutter: at least 4 grown trees within 5 nodes;
  - forester: near woods;
  - quarry: at least 2 granite rocks within 6 nodes;
  - fisher: at least 3 fish nodes within 6;
  - mines: their resource within 2 nodes;
  - well: ground water.

In the app, every player but player 0 is a computer player; `--computer`
makes player 0 one too, to watch a game.

*Known weakness:* on Europe it settles either on a small start (5
buildings, 423 nodes of land after 20000 steps) or on a large one (11
buildings, 632 nodes), depending on the random sequence; about half the
games get each.
