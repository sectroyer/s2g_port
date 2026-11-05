# Mission scripts (RTX)

`DATA/MISSIONS/MIS_nnnn.RTX`: 0000–0009 (the campaign) and 1000–1019 (the
free-play setups of the old maps, MAPS3: players, headquarters positions
that repeat the maps' own, and each player's leader, 0..6 in order). Plain text in the
game's encoding, CR LF lines.

- `[GLOBAL_MAP_SETTINGS]`, `[MAPCOMMANDS]` and `[ENDE]` start sections.
- `!COMMAND a, b, ...` lines carry integer arguments, separated by blanks or
  commas.
- The map is `DATA/MAPS/MISSnnn.WLD` (from `GLOBAL_SET_MAP`).
- The texts are `DATA/TXT/MISS_nnn.ENG` (from `LOAD_MISSION_TEXTS`).

## Commands

The game numbers the commands 1–41 in this order. Arguments in brackets:

| command | arguments | effect |
|---|---|---|
| LOAD_MISSION_TEXTS | n | texts `DATA/TXT/MISS_nnn` |
| SET_ACT_PLAYER | player | the player the next commands are for |
| SET_HOUSE | type, x, y | a finished building |
| ADD_WARE | ware, count | into the player's headquarters |
| ADD_PEOPLE | job, count | into the player's headquarters |
| ENABLE_HOUSE / DISABLE_HOUSE | type | allow / forbid it, for every player |
| ENABLE_ALL_HOUSES | | |
| ADD_ANIMAL | species, count, x, y | |
| GLOBAL_ADD_COMPUTER_PLAYER | player, character | a computer opponent; the character (leader 0..11) sets its difficulty, see [../classic_ai.md](../classic_ai.md) |
| GLOBAL_SET_MAP | n | the map `MISSnnn.WLD` |
| GLOBAL_SET_BOBS | n | the mission's sprite set `DATA/MISnBOBS.LST` |
| GLOBAL_SET_HQ_BOBS | picture, shadow, door | in a mission, every headquarters is drawn with these pictures of the mission's set (shadow, then the building, then the door while it is open; 0 none) and nothing else |
| GLOBAL_SET_PATTERN | landscape | sets the landscape, but the map's own replaces it when the map is loaded (no effect) |
| GLOBAL_SET_PALETTE / MAPBOBS | | read and ignored by the game |
| GLOBAL_SET_COMPUTER_BARRIER | radius, x, y | (up to 10) no computer player builds a military building nearer than `radius` to the node |
| GLOBAL_SET_COMPUTER_ALLIANCE | a, b | computer player a takes player b as a friend (one way; the missions give both ways where meant) |
| FM_MAX_PLAYER / FM_MAX_HUMAN / FM_HQ_POS / FM_CHARACTER | | free-play maps |
| MET_POSITION_OCCUPIED / MET_POSITION_EXPLORED | id, next, x, y, text, goal, radius | |
| MET_CLEAR_ACT_EVENTS | | nothing is watched any more |
| MET_ADD_AS_ACT_EVENT | id | the event is watched |
| MET_END_EVENT | id, next, count, e1, e2, e3, e4, text, goal | |
| MET_HOUSE_AMOUNT | id, next, type, amount, text, goal | |
| MET_PEOPLE_AMOUNT | id, next, job, amount, text, goal | |
| MET_WARE_AMOUNT | id, next, ware, amount, text, goal | |
| MET_LAND_SIZE | id, next, nodes, text, goal | |
| MET_CONTACT_TO_PLAYER | id, next, player, text, goal | |
| MET_FOUND_GOLD / IRON / COAL / GRANITE / WATER | id, next, text, goal | |
| MET_HOUSE_ENABLING | id, t1 … t6 | building types allowed when it happens (255 = none) |
| MET_DIRECT_EVENT | id, next, text, goal | happens at once |
| MET_SET_FINAL_EVENT | id, m1, m2, m3 | winning it opens missions m1–m3 |
| MET_SET_MAP_ELEMENT | id, x, y, element | puts map object `element \| 0xC800` there |

`text` is the story text of the mission's text file; its goal is the text
after it (text + 1). `goal` numbers the goals (1, 2, 3, …). 255 or −1 means
none. In texts, `@` breaks lines.

## Events

Up to 40 events are watched. Every 20 steps (step counter + 6 ≡ 0 mod 20),
each watched event is checked, for the human player:

- **Conditions:**
  - occupied: the node is the player's land;
  - explored: the player has seen it;
  - amounts: the player has at least that many wares, buildings or people
    (the game's counters: every ware and person the player has, wherever
    it is; finished buildings);
  - land size: at least that many nodes;
  - found: a geologist found that resource;
  - contact: the player has met that player;
  - end events: their counter has reached `count`.
- **When the condition is met:**
  1. Its text is shown, if it has one. The game waits while another
     message is open.
  2. Its building types are allowed.
  3. Its `next` event's counter goes up by one.
  4. An end event's events e1–e4 are watched from now on.
  5. A final event wins the mission: it is noted in `SAVE\MISSION.DAT`
     and opens missions m1–m3.
  6. It is no longer watched.

## In the port

`--mission N` plays mission N:
- The map's own headquarters is kept: a SET_HOUSE for a headquarters the
  player already has is skipped.
- The mission's stock replaces the usual start stock.
- Messages appear one after another in a window; the game is paused while
  one is shown, and an event with a text waits until none is (as in the
  game).

*Approximations:*
- Explored and contact use the player's fog of war (land seen).
- An alliance counts both ways (a one-sided one, a computer friendly to
  the player, also keeps the player from attacking it).
- The free-play commands are ignored: the scripts that use them
  (1001–1019) name maps 101–119, which this version of the game does not
  ship.

## Campaign

The game keeps one '0'/'1' character per mission (30 in all) in
`SAVE\MISSION.DAT`; a '1' means the mission may be played. Mission 0 is
always open. Winning a mission (its final event) opens the missions it names.

The port keeps the same 30 characters in `campaign.dat` in the user's
preferences folder. The campaign window (C, or `--campaign`) lists the ten
Roman missions by map title, with the open ones selectable;
`--campaign-start N` starts mission N directly. After a won mission and its
last message, the progress is saved and the campaign window opens again.
