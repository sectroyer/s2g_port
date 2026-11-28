# Messages (the post)

The game tells each human player about events with letters. A letter has a
kind, the time it came, a place (the map can be centred on it) and, for some
kinds, a building picture. A player keeps at most 20; a new one pushes out
the oldest. New letters sound (effect 60 for a military building occupied
or an enemy building taken, none for a new building type, else 64) and light the pigeon next to the menu
bar (IO.DAT 60, blinking; 59 with letters, 62 the bare branch without).

| kind | event | text (ONGAME.ENG) |
|---|---|---|
| 0 | a military building is occupied for the first time | 462 |
| 1 | a geologist found something (not if a sign of it stands within 4) | 463 with 464..468 (iron, gold, coal, granite, water) |
| 4, 5 | no save for 30 / 60 minutes of play | 473, 474 |
| 7 | a mission allows a new building type | 477 and its name |
| 8, 9 | the emergency programme starts, ends | 478, 479 |
| 10 | a storehouse is finished | 480 |
| 11, 12 | a mine is exhausted, a well is dry | 481, 482 |
| 13, 14 | no site for a ship, a ship is ready | 483, 484 |
| 15 | a building of the player was taken | 487 |
| 16 | the player took an enemy building | 486 |
| 17, 18 | a fisher finds no fish, a quarry no stone | 488, 489 |
| 19, 20 | an expedition is ready, has landed | 490, 491 |
| 21 | a lookout tower is occupied | 492 |
| 22 | another player's building occupied or taken pushes the player's border back (not the loser of a building taken) | 494 |
| 23 | a catapult's stone hit a military building | 495 |
| 24 | a building is attacked (one letter per place while it is kept) | 470 |

Each kind belongs to a category (the game's table): military (0, 2, 15, 16,
21..24), the geologists' (1), economy (3, 8, 9) and various (the rest); the
game keeps one list per category. The texts above are the post window's
own (kind 2, an attack too, also shows 470); most letters show the building's
picture, 14, 19 and 20 a ship, 1 none.

The post office window (title 179, 252 × 284; positions from its top-left):

| control | place | picture | text |
|---|---|---|---|
| filters | (15, 25) 36 × 36, then (55 + 36 i, 25) | io172 all, io012 military, io002 geologists, io010 economy, io171 various | 450..454 |
| mission (in a campaign) | (199, 25) 36 × 36 | io061 | 493: the last diary message again |
| the letter | (11, 69) 230 × 162 | | "List: n/m - Czas: h:mm:ss" (476), the text ('@' breaks lines), the building; 469 when there are none |
| first .. last | (50 + 29 i, 240) 28 × 24 | io084..io087 | 456..459 |
| help | (18, 236) 30 × 32 | io207 | 504 |
| delete | (213, 240) 24 × 24 | io088 | 461 |
| go to (a letter about a place) | (189, 240) | io089 | 460 |
| to save (a save reminder) | (165, 240) | io156 | 485: the save window |

*In the port*: the letters are kept with a saved game in a file of their
own next to it (`.post`, see [../formats/savegame.md](../formats/savegame.md)), and
are also printed to the terminal; all kinds the port has events for are sent.
