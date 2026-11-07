# User-interface graphics

## RESOURCE.DAT / RESOURCE.IDX

A named item archive (see [idx_dat.md](idx_dat.md)) with the window parts
of the game screen:

| names | content |
|---|---|
| `font09`, `font11`, `font14` | fonts (see [font.md](font.md)) |
| `roemerpal` | the palette for these pictures |
| `msk_6_*`, `msk_8_*`, `msk10_*`, `msk12_*` | the screen's frame for 640×480 … 1280×1024 (`_1` the whole screen, `_2l`/`_2r` its halves for the split screen): a 12-pixel border around the map. *In the port* the frame of the nearest size is fitted to the window (its corners as they are, its edges repeated) |
| `dskbobol/or/ul/ur`, `dskov*`, `dskbobic` | the desktop frame's corner statues (o/u top/bottom, l/r left/right: 48×84 at the top, 96×112 at the bottom, in the screen's corners), side strips (for the split screen) and the menu bar (centred at the bottom) |
| `handa`…`handl` | mouse pointers (hands) |
| `leftbord` (35×20), `titleact`/`titlepas`/`titleslc` (64×20), `rghtbord` (34×20) | a window's title bar: left end with the close button, middle (active, passive, selected), right end |
| `leftfram`, `rghtfram` (10×64), `bottfram` (64×11) | a window's sides and bottom |
| `patter01` (32×32) | window background |
| `closicup/dn/sl`, `zoomic*`, `iconic*`, `dmmyic*` (16×16) | title-bar buttons: up, down (pressed), selected (under the pointer) |

## IO.DAT / IO.IDX

| names | content |
|---|---|
| `back_00`…`back_11` (64×64) | textures for buttons and panels, in pairs per colour (stone, red, green, green, red, brick): the even one lit (a button under the pointer), the odd one as usual. The game's windows use the grey pair (0/1), the menus and the options the second green (6/7), quitting the red (2/3), the menu bar the first green (4/5) |
| `rahm_00`…`rahm_05` (32×32) | frame textures |
| `iocon_000`… | menu icons (tools, wares, soldiers, arrows, flags, settings...) |
| `iobob_*`, `cast_*` | pictures (portraits of the opponents, mission banners...) |

The game names its icons `ioNNN` and finds them as `iocon_NNN` in IO.IDX
by name. That is item NNN + 18 for all of them but two: `iocon_300` and
`iocon_301` (a military building's gold stopped and on) are items 226 and
227, where 208 and 209 would be.

Some icons by item index: 20 settler, 21 information, 22 flag with arrows,
23 burning house (demolish), 24 storehouse, 25 crossed swords (attack),
26 runner, 27 bugler, 28 scales, 36 magnifier, 40 red cross, 44 road,
66/67 landscapes (map), 68 hut, 69 house, 70 castle, 71 and 72 blue flags,
73–76 question and exclamation marks (green, red).

## Ware icons

The landscape's map archive holds two pictures per ware: `2200 + graphic`
for a ware lying at a flag, and `2250 + graphic` for the larger icon used in
stock lists (the graphic from the ware table, see
[../rules/economy.md](../rules/economy.md)).

Job icons follow at `2300 + job` (30 pictures, helper 0 to general 29),
used on the people page of a storehouse's window.

## Window icons (IO.DAT)

| index | picture | used for |
|---|---|---|
| 134 | sacks and gold | distribution of goods |
| 198 | wares in a list | transport order |
| 137 | tools | tools |
| 166 | laurel | general statistics (window icon) |
| 135 | sacks and a chart | ware statistics |
| 132 | house and a chart | buildings |
| 93 | barrel and gold | inventory |
| 136 | house with a gear | productivity |
| 133 | soldiers | military |
| 175 | ship | ship register |
| 37 | computer and disk | options |
| 167–173 | | statistics: land, buildings, inhabitants, merchandise, military, gold, productivity |
| 217 | angel | statistics: defeated enemies |
| 101–112, 191–192 | | the military window's less/more buttons |

The window titles and tooltips are in `DATA/TXT/ONGAME.ENG`: 175 main
selection, 148 inventory, 142 buildings, 147 productivity, 500–518 the
military window (fewer/more recruits, weaker/stronger defence,
fewer/more defenders, fewer/more attackers, inland, centre, border),
520–527 the statistics.

*In the port* the main selection's icons for distribution (134) and
inventory (93) were matched by their pictures.

## Start screens

The screens before a game are drawn on the pictures `GFX/PICS/SETUPnnn.LBM`
(640×480, each with its own palette). The game picks the picture by
screen:

| screen | picture |
|---|---|
| title | 997 (German edition) or 998 |
| main menu | 10 |
| map choice and its settings | 15, 13 |
| Roman campaign | 896 (895 after the last chapter) |
| world campaign | 666, 667 |
| credits | `GFX/PICS2/CREDITnn.LBM` |
| no data | 899 |

Texts (`ONGAME.ENG`): 340 the title, 341 campaign, 342 continue the last
game, 343 load a game, 344 unlimited play, 345 introduction, 346 credits,
347 quit; 348 unlimited play settings, 349 "player %ld", 350 in game?, 351
leader, 352 mode, 353 start, 354 back, 359 map choice, 360–379 the
unlimited play maps' names, 380 "(%d x %d) - %d players", 384–387 the
objective (none, three quarters of the map, total domination); 394 the
campaign, 395 choose a chapter, 396 play it, 397 back, 400–409 the ten
chapters.

The unlimited play maps are in `DATA/MAPS3` (the game's own),
`DATA/MAPS2` (the world) and `DATA/MAPS4` (the Gold Edition's).

Unlimited play's setup (348) is drawn on SETUP015 in the picture's 640 × 480
pixels (rects x, y, w, h): the title centred in (70, 20, 500, 20) in font14;
the headers 350 (100, 70, 150), 351 (230, 70, 130), 352 (440, 70, 100); per
player of the map, row y = 90 + 30 i: its colour (30, y, 20 × 20; the
picture palette's 129 + 4 i), "Player %ld" (349) in (50, y, 100), in game
(155, y, 40 × 20: io014 a tick / io022 a cross); while in game the leader
(230, y, 130 × 20, NAMES 250 + leader; a click takes the next) with the
portrait (375 + 10 (i & 1), y − 14, 36 × 47) and the mode (440, y, 100:
NAMES 170 + mode, 0 human, 2 computer; a button for the first two players,
text for the others). The options, 170 wide in three columns at x 40, 230,
420, labels at y 320 and 360, buttons at 340 and 380: scenario 357 (the
map's name in quotes: opens the map choice) and alliances 429 (430 each for
himself, 431 humans against computers, 432 by nation: players of the same
nation are allied); goal 384 (385..387) and wares in the headquarters 425
(426 small, 427 normal, 428 large: the start stock × 1, 2, 4); exploration
423 (418 on, 419 off: the whole land seen) and start position 424 (420 in
order, 421 random: the headquarters' places swapped 100 times at random).
Start 353 (40, 414, 170 × 20, green) and back 354 (420, 414, red); below
them the game shows DOS memory lines (566..568), which the port leaves out.
The map choice (359) is a 213 × 278 window over it: the tab's maps listed at
(16, 25) 74 × 172 with a scroll bar at (94, 25) 172 high, the tabs 575 own
(WORLDS, *.SWD), 576 old (DATA/MAPS3) and 577 new maps (DATA/MAPS4; the tab
it opens on) at (114, 25 / 47 / 69) 20 high, Ok 382 (114, 133) and back 383
(114, 165) 30 high, and the chosen map's four lines from (16, 197) 15 apart:
'name', "author: x" (578; 591 for a map that does not fit), "width:w
height:h" (579, 580), "Players: n" (written by the game itself, "Spieler" in
German). The world campaign's maps (DATA/MAPS2) are not offered. *In the port* the second player's mode
stays the computer (the game's second human plays on a split screen).

While a game is set up or loaded the game shows a loading picture: by the
map's landscape one of SETUP801, 802, 803, 805, 806 (greenland), SETUP804
(wasteland) or SETUP810/811 (winter), or in the world campaign the
continent's own (GFX/PICS/MISSION/<map name>.LBM), with the map's title
written on it in font14, centred 50 pixels above its bottom. *In the port* it stays
for a second and a half, or until a click or key.

The main menu's nine buttons are 200 × 20 from (60, 140) of the picture, 30
apart: 341 Roman campaign, 573 world campaign, 342 resume, 343 load (the
game's load window over the menu), 344 unlimited play, 389 options, 345
introduction, 346 credits, 347 quit (red). The options (390, screen 4) show
the resolution (212..215) at (170, 120), the button "resolution in the
game" (391) at (170, 150) 300 × 20 and back (393) at (220, 440) 200 × 20.
*In the port* the resolution button switches full screen, and the line shows
the game's resolution nearest to the window's width.

The world campaign's screen (10) is SETUP990 (the green background) with
WORLD.LBM at ((640 − w) / 2, 30) of it, and for each continent the game's
record (63 bytes from 0x1F9BF3): the chosen one marked with IO iobob_03 at
its first point, every conquered one with a castle (iobob_04) at its second
point; start (574) at (240, 380) and back (354) at (240, 410), 160 × 20,
red. A continent is always chosen (Europe at first). No title. A continent
won ends with the game-over window (the winner's portraits); its "End game"
shows SETUP667 with 581 "You rule this continent!" (with every continent
won SETUP666 and 582), then the main menu. (The credits
are on black, not on SETUP990.)

The Roman campaign is two screens on SETUP896: the campaign (394 at (170,
40)) names the chapter to play at (170, 130) (the last one played) with
"choose chapter" (395) at (220, 150) 200 × 20, "play chapter" (396) at
(220, 260) and back (397, red) at (220, 440); the chapter selection (398)
has the ten chapters (400..409) 300 × 20 from (170, 125), 25 apart, the
closed ones disabled, and back (399, red) to the campaign screen. Every
"back" on the start screens is red like quit.

*In the port:* the title (click to go on), the main menu as above, the campaign's
chapters (the open ones can be played) and unlimited play as above (each
player's leader, NAMES.ENG 250..261: three per nation, Romans, Vikings,
Japanese, Africans, sets the nation and the computer player's difficulty;
the objective, see [../rules/objectives.md](../rules/objectives.md)). Esc
in a game opens the main menu. The credits (346): pages of `DATA/TXT2/CREDITnn.ENG` (plain text, one
line per line) on picture 990, the first pages with the person's photo
from `DATA/CREDITS.LST` (drawn with `GFX/PALETTE/PAL5.BBM`); a click turns
the page. The introduction (`VIDEO/INTRO.SMK`, see [smacker.md](smacker.md)) plays
when the game starts and from the main menu (345).

## The game menu

The game menu (F12 and the main selection; title 155, 244 × 434; places
from the window's top-left; ioNNN = IO.DAT NNN + 18):

| place | control |
|---|---|
| (12, 46 + 12 i) 222 × 16 | texts 0..3: the game, its edition, copyright, version |
| (17, 108) 36 × 36 + label (55, 108) | io061, 182 the keyboard layout |
| (17, 148) + (55, 148) | io061, 251 the ReadMe |
| (17, 192) + (55, 192) 134 × 36 | io030, 129 load a game |
| (17, 232) + (55, 232) | io029, 128 save the game |
| (17, 280) 36 × 40 | effects on/off (io096 on, io097 off; 220) |
| (58, 280) 36 × 40 | music on/off (io098, io099; 222) |
| (99, 280) 128 × 20, (99, 300) | the MIDI player (188), the CD player (181) |
| (17, 330) 120 × 20, (137, 330) 20 × 20, (157, 330) 50 × 20, (207, 330) | music volume (223): left arrow io020, bar, right arrow io021 |
| (17, 352) … | the effects' volume (221), the same |
| (39, 385) 168 × 24, red | 211 back to the main menu |

*In the port* the arrows move a volume by 10, and under the game's menu
the port adds picture options (252, full screen) and quit (125, with the
game's "End game?"). The switches and volumes are kept in `options.dat` in
the user's data folder.

The save and load windows are 250 × 340 (save, 194 "Save game?") and
250 × 320 (load, 195 "Load game?"): the slots 218 × 20 from (16, 22), 22
apart, ten when saving and eleven when loading (the last the automatic
save), each "#n: 'map'-H:MM" or 316 for an empty one (a button when saving,
plain text when loading); cancel 217 at (20, 255) 210 × 20 (loading 275);
when saving, "Automatic save" 555 centred in (25, 280, 200) and its five
choices 556..560 (off, 15, 30, 60, 120 minutes) 40 × 20 from (25, 300), the
current one pressed. *In the port* the slot label leaves out the game's
running save number.

## Pigs at pig farms

A finished pig farm is drawn with its pigs: one more for every 15 points of
productivity, at most 5. Pig 0 is map sprite `2100 + (step / 2) % 12` with
shadow 2160; pigs 1..4 are `2112 + (12 i + step / 2) % 48` with shadow 2161.
Where they stand, relative to the building, per nation (Romans, Vikings,
Japanese, Africans):

| pig | 0 | 1 | 2 | 3 | 4 |
|---|---|---|---|---|---|
| Romans | −17,0 | −25,11 | −8,8 | −18,21 | 2,20 |
| Vikings | 8,−5 | 25,−13 | −11,7 | −31,12 | −13,16 |
| Japanese | −16,−1 | −36,−2 | −34,7 | −16,11 | −22,21 |
| Africans | 2,−9 | −17,3 | 16,2 | −26,14 | −6,13 |

The pigs drawn count for the ambient sounds (see [sound.md](sound.md)).

## Building icons

`MBOB/ROM_ICON.LST`, `VIK_ICON.LST`, `JAP_ICON.LST`, `AFR_ICON.LST`, in
the maps' nation order (Romans, Vikings, Japanese, Africans): the picture
of every building type for the building menu, at the index of the type's
graphics id (building table byte 1). For example woodcutter 17,
sawmill 33, fortress 9, headquarters 0.

## In the port

`src/render/ui.h` draws windows from these parts:
- the title bar from its three pieces, sides and bottom tiled, the
  background tiled;
- buttons as a background texture with a light and dark edge;
- text with the game fonts, tinted through their player-colour pixels.
  Starting the ramp at palette index 1 gives the game's yellow text
  (`roemerpal` 1–4 run from yellow to orange).

The building window shows what is in a building:
- construction materials built in / needed (delivered);
- a workshop's inputs (in store / capacity) and products;
- a storehouse's whole stock;
- a military building's soldiers by rank and its coins.

It has buttons to demolish the building, or to attack it if it is an
enemy's. The flag window has "build road" and "remove flag".

The menu bar at the bottom of the screen is `dskbobic` with four buttons
37×34, 37 apart, from (centre − 74, bottom − 36): io032 the map (208), io174
the main selection (175), io065 the building sites (253, construction aid)
and the post (179): io041 a pigeon on a branch while a new letter waits (until
the post is opened), else io044 the bare branch; the number of letters is
written centred 10 px above the button's bottom when there are any. There is
no button back to the headquarters (the main selection's "centre of country"
does it). The mouse pointer is `handa`.

The action window opens on a free node of the player's land and offers a
flag and every building that fits there, with the building's name in the
title bar while hovering.

## The map window

The game's map window (157, the map's width + 38 by its height + 88, at
least 144 each) shows the map from (19, 29) one pixel per node (rows half
as tall), with three buttons 36×36 from (19, h − 52), 36 apart: io067 the
players' land, io068 buildings, io069 roads; and, not in low memory, the
zoom io090 at (w − 55, h − 52). They have no tooltips. *In the port* the land is tinted with
each player's middle palette shade (128 + 4 × player + 1), buildings and
flags are drawn in it, roads light brown, unseen nodes black; zoom shows half
the map around the view. A click centres the view there. The view's centre
is marked with map picture 23 (four orange arrows pointing at it), as the
game draws it.

## Tooltips

Pointing at a button shows its name from ONGAME.ENG next to the pointer:
building and flag windows (246 build road, 503 demolish, 506 geologist,
507 scouts, 508 remove flag, 509 attack, 502 next page, 519 ships/boats, 535
expedition, 545 production on/off, 547 send out, 548 take no
more in, 553 select all), the menu bar (208 map, 175 main selection, 253
construction aid, 179 post), the post (456..459 first ..
last letter, 460 go to, 461 delete), the ship register (528..531, 532 go to
the ship, 534 target harbour, 552 stop the expedition, 536..541 the ways, 542
found a colony) and the map window (521 buildings, 206 zoom).

Window backgrounds: `patter01` (32 × 32) tiled over the client area of
every window; the main selection (175), distribution (174), tools (184),
transport (189) and the game-over window (561) are filled with IO `back_05`
(the dark green stripes) instead.

Help lines (the text naming what the pointer is over, along a window's
bottom) are written in the window font (font11), as the game's style 0 has
it.

## Moving windows

Like the game's, a window can be dragged by its title bar (not the close
button); it keeps its place until the program ends. Building and flag
windows open where they are asked for each time; the building menu is a
pop-up and stays where it opened.

## The main selection

Window 175, 190×238: a row of three buttons 54×44 at y 22 (x 12, 68, 124):
distribution io116 (139), transport io180 (260), tools io119 (184); a row
of four 40×44 at y 70 (x 12, 54, 96, 138): general statistics io148 (185),
ware statistics io117 (143), buildings io114 (142), inventory io196 (148);
a row of three 54×44 at y 118: productivity io118 (147), military io115
(140), ship register io157 (187); the game menu io019 (205) at (12, 183),
166×32. A help line at (12, 166), 166×12, names the button under the
pointer.

## The main menu

On its picture (640×480, scaled with it): the title (340) centred above the
buttons at y 56; eight buttons of 200×19 from (57, 141), 30 apart: Roman
campaign (341), world campaign (573), resume the last game (342), load
(343), unlimited play (344), the introduction (345), the credits (346) and
quit (347, red); the copyright line (355) at (21, 462).

## The diary

Mission messages open in the diary (title 180): 600×440, the text from
(20, 30) to 40 pixels less than the window's width minus the picture's,
the picture (IO.DAT 234, Octavius with his sword) 30 pixels from the
bottom right, and *Continue* (144), 100×20, centred 50 pixels above the
bottom; with a gate, *Continue* and *Enter gate* (145) side by side
(150 pixels left and 50 right of the centre). Without a picture the window
is 500×300.


The diary has one more form in the game, 500 × 300 without the picture,
which missions do not use. The message of a mission's winning event has
*Continue* with a second button, red: *Enter gate* (145; "Zakończ" in the
Polish texts). *Continue* goes on playing the conquered land; *Enter gate*
ends the chapter. The next chapters are open either way.

The chapter's end is a start screen of its own: the gate (SETUP896; after
the tenth chapter SETUP895) with ONGAME.ENG 422 "You have successfully
completed chapter %d." in font14 centred in (40, 420) 560×40 of the picture
(no text after the last chapter). In the world campaign the same screen
shows SETUP667 with 581, or with every continent conquered SETUP666 with
582. Any key or click goes on to the main menu. (The game's fonts by number:
0 font11, 1 font14, 2 font09.)

## The activity window

A click on the map opens a building's window for the player's own
buildings, the attack for an enemy's military building, headquarters or
harbour in sight, and the activity window (156) for everything else, a
flag too. The window's tabs come from a table in the game (32 bytes per
entry: a test on the node, the picture ioNNN = IO.DAT NNN + 18, whether it
is a tab, the button code, the tooltip, the next entry, its first child
and a drawing function). The top row, tabs 36×45 from (10, 20), takes, in
this order, those whose test passes (at most five):

| tab | picture | tooltip | when | its buttons |
|---|---|---|---|---|
| headquarters | io000 | 249 | placing the headquarters | build it |
| build | io000 | 230 | a building fits | the size tabs |
| erect a flag | io027 | 231 | a flag fits | flag io052 (243); a landing flag io076 (245) next to water |
| attack | io007 | 236 | an enemy's building to attack | the attack |
| demolish | io005 | 233 | the player's building (not the headquarters) | io014 (233) |
| the flag | io052 | 234 | the player's flag | road io047 (246); water way io077 (248) next to water; remove io100 (234), not the headquarters' flag; geologist io002 (254) and scout io078 (255), not at a finished storehouse |
| dig up the road | io001 | 235 | a road on the node | io014 (235) |
| display options | io018 | 252 | always, on any land | observation window io090 (158), house names io206 (257), to the headquarters io162 (258) |

The attack tab (from the window's corner): with no soldier to send,
*No attack possible!* (265) in (16, 66, 176, 30). Otherwise less io121
(13, 69, 24×32, 270), the number in (43, 69, 52×32), more io120 (97, 69,
269), strong io012 (125, 69, 32×32, 267, chosen at first) and weak io013
(157, 69, 268) on the red background (style 4), attack io007 (125, 103,
64×32, red, 271), and k = min(n, 4) quick buttons io186… (13 + 110/k · i,
103, 110/k × 30, 266): the first sends one soldier, the last all n, those
between (i + 1) · n / k.

While a road is being built (a click on its end) the row is instead
buttons, 36×36: flag io052 (243, where a flag may stand), landing flag
io076 (245, next to water), stop building the road io092 (259).

The second row starts at (10, 65): sub-tabs are 36 wide (the build tab's
sizes: huts io049 (239), houses io050 (240), castles io051 (241), mines
io058 (242)); plain buttons share the row's 180 pixels. The build tab's
buildings are 36×36, five to a row from (10, 110), in the game's order:
woodcutter, forester, quarry, fishery, hunter, barracks, guardhouse,
lookout tower, well; sawmill, slaughterhouse, mill, bakery, smelter,
metalworks, armory, mint, shipyard, brewery, storehouse, watchtower,
catapult; farm, pig farm, donkey breeder, fortress, harbour; the gold,
iron, coal and granite mines. A row of tabs is drawn red, the rest of the
row filled with IO.DAT 3, a green strip over its lower 13 pixels and the
chosen tab green on top. A help line runs along the window's bottom (11,
h − 31).

*In the port* there are no landing flags or water ways (the port's boats
take ordinary roads over water), the road being built is laid out with
the port's own preview, and a building's window has its own demolish.

## The observation window

158: a second view of the map, 260×190 (then 300×250, 340×310), which
stays where it was opened. Four buttons of 36×36 along its bottom, over
the view, from the middle less 72: the zoom (IO.DAT 36; 1, 1.3, 1.6, 1.9,
2.3 times), follow the figure nearest the middle (43), the main view goes
there (107), a bigger window (109; 108 when it is the biggest). A drag in
the view moves what it shows. (Sizes and buttons as Return to the Roots
has them.)


The game has two of them: the display tab opens the free one (the first
when both are open); clicks go to the one drawn on top.

## The attack

On an enemy's military building, headquarters or harbour in sight the
activity window has the attack tab (98) and the display options. From the
tabs' corner (10, 20): less (139) at (3, 49) and more (138) at (89, 49),
26×32, the number between them; strong (30) and weak (31) soldiers at
(117, 49) and (146, 49), 30×33; up to four quick numbers (204–207, a
quarter, a half, three quarters and all of those available, or 1–4) side
by side in 112 pixels from (3, 83); and the attack (25, red) at (117, 83),
59×32. With none available it says *No attack possible!* (265).

## Help

The question mark (IO.DAT 225) in a building's window opens the game's
help on it: `DATA/ONLINE/HELPnnnn.ENG`, nnnn the building type, in a text
window titled *What is this?* (183), 280 pixels wide. The windows' help
texts are HELP1000–1010, each with its window's size in a table of the
game's (12 bytes each: the file, width, height, the title 183): the
military options 240×120, the merchandise statistics 260×164, the military
settings 330×270, the comparison 260×160, the ship register 260×145, the
tools 290×100, the distribution 290×100, the post 290×100, the building
statistics, the transport and the inventory 320×100. *In the port* the question mark sits in each of those windows' bottom right corner.


## Questions

Two windows ask before something cannot be undone:

| window | size | title | contents |
|---|---|---|---|
| demolish | 200 × 200 | 197 "Demolish?" | the building as on the map (with its shadow, standing at x 100, y 107 of the window), its name below (y 120); buttons at (14, 140) 66 × 40 yes (io014, red, "Do it!" 216), (82, 140) 66 × 40 no (io022, grey, "Cancel!" 217), (150, 140) 36 × 40 go to (io089, grey, "Go to" 219: moves the view there, the window stays) |
| end game | 240 × 100 | 190 "End game?" (198 "End chapter?" in a campaign mission) | (16, 24) 70 × 56 yes (io014, green, 216), (88, 24) 70 × 56 no (io022, red, 217), (160, 24) 64 × 56 save (io029, grey: the save window) |

Button backs by the game's style number s: IO textures 2s, 2s + 1 (0 grey,
1 red, 3 green). A disabled button ignores clicks and is drawn greyed (the
game runs its rect three times through shadow tables; *in the port* each
colour becomes its grey). The demolish window opens from a building's window and the
activity window; the end-game window from Alt-Q and the game menu's quit.
*In the port* the main menu's quit leaves without asking, as in the game.

## The economy windows

Four windows from the main selection; values move only with their − and +
buttons (the bars show them: a sunken frame filled to (w − 6) · value / 100,
palette 0x89 below 15, 5 below 50, 45 from 50). Each has a help button
(io207) and "Use default values" (io173, 543). Positions from the window's
top-left:

| window | size, title | contents |
|---|---|---|
| distribution | 226 × 256, 174 | six group tabs (11 + 34 g, 21) 34 × 34: io062 food, io072 grain, io063 iron, io073 coal, io064 boards, io074 water (300, 303, 301, 304, 302, 305); the group's name (15, 53, 200, 20); per building j at y = 78 + 34 j: − io121 (25, y) 26 × 26, bar (53, y + 6) 120 × 16 with the building's name over it, + io120 (176, y); steps of 10; help (16, 209), default (178, 208), 30 × 32: the group's defaults |
| military | 168 × 298, 176 | seven rows at y = 25 + 32 i: − (17, y) 26 × 26, bar (45, y + 4) 76 × 16, + (124, y); icons io101/102, 103/104, 105/106, 191/192, 111/112, 109/110, 107/108, texts 500/501, 510/511, 512/513, 514/515, 516, 517, 518; steps 10, 25, 25, 25, 10, 10, 10; help (18, 250), default (120, 250) |
| tools | 166 × 432, 184 | twelve rows at y = 25 + 28 i: − (15, y), bar (43, y + 4) 80 × 16, + (126, y), icons io123/122 … (the hammer io125/124), named by the tool (NAMES 16..27); steps of 10; a help line (11, 364) 144 × 16 naming what the pointer is over; help (18, 384), default (118, 384) |
| transport | 166 × 333, 189 | the 14 places as a zig-zag: (x, 25 + 17 i) 30 × 30, x = 20, 52, 84, 116, 84, 52 repeating, each the group's ware picture (food io062, weapons io093), named NAMES 180 + group, the selected one pressed (the fifth at first); top io197, up io015, down io016, bottom io198 at (118, 235 + 20 k) 30 × 20 (261..264), moving the selected group one place at a time; help (18, 285) 30 × 30, default (60, 285) 48 × 30 |

## The productivity window

Title 147, 246 × 376. Twenty building types (woodcutter, quarry, fisher,
hunter, sawmill, mill, bakery, well, farm, pig farm, slaughterhouse,
metalworks, armory, mint, brewery, shipyard, gold, iron, coal and granite
mine) in two columns of ten, cell (15 + 110 col, 18 + 32 row): the
building's picture (30 × 32), its name and a bar of the type's productivity
(70 × 12, coloured like the other bars). In a campaign a type not allowed
yet shows io170 instead. A help line at (12, h − 34) names what the pointer
is over.

## Game over

Title 561, 240 × 240: "Winner" (564), or "Winners" (565) with allies, at
y 40; the portraits of the winner and its allies side by side in the middle
(36 × 48 each from y 70, x from (240 − 36 n) / 2), each with an 8-pixel
strip of the player's colour under it; Continue (562) at (50, 170) and End
(563, red) at (50, 194), 140 × 22.

The portraits come from the game's leader table (12 bytes per leader:
nation, difficulty, picture name): leaders 0..11 (NAMES 250..261) show IO.DAT
cast_30, 18, 19, 28, 23, 22, 21, 20, 27, 25, 29 and 24.

## The buildings window

Title 142, 187 × 370. The 31 building types as 32 × 32 icons in four
columns of eight, the right column first (x = 18 + 40 × column, y = 20 +
39 × row), in the game's order (right column: fortress, catapult,
watchtower, guardhouse, barracks, lookout tower, harbour, storehouse; then
the mines, shipyard, mint, armory and metalworks; then iron smelter,
donkey breeder, brewery, pig farm, slaughterhouse, farm, mill and bakery;
left column: well, hunter, fishery, sawmill, quarry, forester, woodcutter); in a
campaign a type not allowed yet shows io170. The help button takes the
last place of the left column, (18, h − 68); a help line along the bottom
names what the pointer is over. *In the port* each icon has its count
under it (sites in brackets).

## The inventory

The window is 167×370, titled *Inventory* (148), and shows the stock of all
the player's storehouses together: either the 31 wares, in their own order,
or the 30 jobs, in the game's order of job numbers (strings 120 + job):
0, 19, 20, 1, 3, 5, 2, 6, 4, 7, 13, 14, 8, 9, 10, 12, 11, 15, 18, 16, 17,
28, 21, 27, 29, then the five soldier ranks 22–26.

Items sit in blocks of nine, 80 pixels high: a row of four (x = 14 + 28k)
over a row of five 40 lower (x = 28k). Each is a 28×40 box from (15, 21)
plus that place. Its pictures come from the map archive and are drawn by
their origin inside the item panel (which starts at (11, 22)), at the box
plus (0, −8): first the frame 2298, then the ware (2200 + the ware table's
graphic) or the job (2300 + the job table's picture), then the count's
plate 2299 18 lower. The count is right-aligned 12 pixels in and 15 down,
yellow, or red when there is none. Pointing at an item puts its name on
the help line at (12, 306).

At the bottom (h − 47): the help button (io207, 30×32, at x = 16) and the
wares/people switch (io066, 64×32, at x = 50, tooltip 502).

Job pictures follow the job numbers, except for jobs 21–28: scout and
the ranks are 2326, 2321–2325, and 27, 28 are swapped (2328, 2327).

## Building windows

A building's window is titled with its name (NAMES 50 + type) and is
226×194, or 167×416 for a finished storehouse, headquarters or harbour.
The content is drawn in a panel from (11, 22); its pictures are placed by
their origins, in panel coordinates below.

Bottom row (y = h − 47, 32 high): help io207 (16, 30 wide, 504), demolish
io005 (50, 34 wide, 503; not the headquarters), then what the building
has, and "go to" io089 (w − 47, 30 wide, 219) on the right. After demolish
(x + 6): a workshop's production switch io178 / io179 when stopped (32
wide, 545), the shipyard first having its ships/boats switch io200 / io201
(48 wide, 519) and the production switch 54 further on; a military
building's gold switch (32 wide, 273); a storehouse's page button io066
(right after demolish, 34 wide; the headquarters' 66 wide at x 50, 502).

**Construction site:** the finished building's picture and shadow (the
nation's 250 + 5·gfx and the next one), its origin at the panel's centre
and 85 above its bottom; *Construction site* (505) centred at y 22.

**Workshop:** the picture 105 above the bottom. The worker's picture in a
frame (map 2298) at (17, 17), and *(the house is not occupied)* (544) at
y 28 while it has none; the product(s) framed at (w − 24 (i + 1) − 7, 17)
(the panel's width), the donkey breeder's donkey instead at (w − 31, 17).
The productivity bar at (59, 31) in the window, 106×16, coloured by value
(< 15 red, < 50 yellow, else green) with "n%" in it. Each input is a row
at y = 50 + 28 i: as many of its picture as it has room for, 24 apart and
centred on x 113, a darkened strip behind them (24 high, from 12 above and
to the left; shaded three times the way shadows are drawn), and the wares held drawn bright over it. Mines put their
three foods in one row at y 50 (x = 113 − 36 n + 48 i + 24 j).

**Military building:** the picture 90 above the bottom; a sword framed at
(17, 17) and a shield at (w − 31, 17); the gold coins as an input row, 22
apart; the soldiers in a darkened row at y 76 as wide as its room (22 per
soldier, centred on 113), each by its rank's picture at y 88, weakest
first.

**Storehouse:** the wares (31) or people (30) as in the inventory, each
with its count right-aligned 13 in; io204 at (+8, −7) marks "no more in",
io203 at (+8, +7) "send out". Above the bottom row (y = h − 81, 32 high,
from x 16): "send out" io193 (547), "no more in" io194 (548) and select
all io205 (553), each (w − 32) / 3 − 2 wide, 4 apart; a harbour has a
fourth, its expedition io158 (535), and the four are (w − 32) / 4 − 2
wide. The first two choose which setting a click on an item switches
("send out" at first, shown pressed); select all switches that setting on
for every item of the page, the next time off again. A help line at (12,
305). The headquarters' third page is its reserve: *Reserve* (272) centred
at y 65, then per rank (30 apart) its picture framed at (22, 98), held/
wanted right-aligned at x 98, y 92, and − and + text buttons (24×24) at
(52, 109) and (116, 109) in the window, with the rank's name as tooltip.
On the reserve page the three store buttons are disabled; the expedition
button is disabled while the harbour prepares one.

## Labels on the houses

With the houses' names (C) and status (S) shown, the game writes on each of
the player's houses, centred on its node: the name (NAMES 50 + type) 24
pixels above it, colour 132; the status 16 above it: a site
"(under construction)" (549, 132); a workshop without its worker (544) or
stopped (546) in 137 (red), else, if it makes something, "(n%)" in 137
below 15, 5 (yellow) below 50, 45 (green) from 50; a military building not
occupied (544, 137), "(1 soldier)" (550) or "(n soldiers)" (551) in 132.

## The marks on the map

At the top right of the map, from (w − 44, 20) leftwards 36 apart: the
cheat (io057) when it is on, acceleration (io146) when the game runs
faster, the zoom (io018) while the view is doubled.
