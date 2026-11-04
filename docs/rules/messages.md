# Messages (the post)

The game tells each human player about events with letters. A letter has a
kind, the time it came, a place (the map can be centred on it) and, for some
kinds, a building picture. A player keeps at most 20; a new one pushes out
the oldest. New letters sound (effect 60 for a military building occupied
or an enemy building taken, else 64) and light the pigeon next to the menu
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
21..24), the geologists' (1), the game's own (3, 8, 9) and the economy (the
rest). The post window's filters show all letters (text 450), the military
ones (451) or the geologists' (452). The texts above are the post window's
own (kind 2, an attack too, also shows 470); most letters show the building's
picture, 14, 19 and 20 a ship, 1 none.

The post window shows one letter: "List: n/m - Czas: h:mm:ss" (476), its
text ('@' breaks lines), the building; buttons first, previous, next, last
(IO.DAT 102..105), go to the place (107, text 460) and delete (106, 461);
469 when there are none.

*In the port*: the letters are kept by the app, not in saved games, and
are also printed to the terminal; all kinds the port has events for are sent.
