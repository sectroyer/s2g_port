# Objectives (unlimited play)

Unlimited play has three objectives (texts 385–387): none, three quarters
of the map, and total domination.

The game's check (players in order, the first to meet it wins):
- **three quarters**: the player's land together with its allies' is at
  least 75% of all the land the players own;
- **total domination**: none of the player's enemies (the others that are
  not its allies) has a building left.

*In the port:*
- the objective is checked every 100 steps (step ≡ 50 mod 100), as above;
- player 0 with no building left has lost;
- the end window (561 game over, 564 the winner) lets the player go on
  (562) or end the game (563), back to the main menu.

## The world campaign

Nine continents, each a map of MAPS2: Europe, Africa, North and South
America, Greenland, Australia, North and South Asia, Japan. The world map
(GFX/PICS/WORLD.LBM) shows them; WORLDMSK.LBM tells which pixel belongs to
which (the port finds each continent's mask value at a point inside it).
Europe is always open; a conquered continent opens the (up to three) it
borders: Europe → Africa, Greenland, North Asia; Africa → Europe, South Asia;
North America → Greenland, South America; South America → North America;
Greenland → North America, Europe; Australia → South Asia, Japan; North Asia
→ Europe, Japan, South Asia; South Asia → Africa, North Asia, Australia;
Japan → North Asia, Australia. Continents not open yet are drawn darker
(DATA/REMAP.DAT: a 4-byte header, then a new palette index for each of 256).

A continent's game has every player of its map: the human player against the
computers, which are allied with each other. A player wins when no other
player has a headquarters left; then the continent is conquered ("you have
conquered this continent", 581; with all nine "you have conquered the
world", 582). *In the port* the conquered continents are kept in
`world.dat` in the user's data folder, the world map opens from the globe
button on the campaign screen (the game's way to it is not known), and the
computers' leaders are the map's defaults.
