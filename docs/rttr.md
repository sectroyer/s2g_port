# Return to the Roots

[Return to the Roots](https://www.rttr.info/) (RttR:
[s25client](https://github.com/Return-To-The-Roots/s25client) and
[libsiedler2](https://github.com/Return-To-The-Roots/libsiedler2), GPL 2.0
or later) is the long-standing open-source engine for The Settlers II™ and
the reference for the game's file formats. S2G_Port is a separate project
and takes no code from it. Many of the game's facts S2G_Port uses are the
same as RttR's, and RttR documented them first; they are listed here with
where RttR has them (paths in s25client unless libsiedler2 is named).

| S2G_Port | what | RttR |
|---|---|---|
| building records (imported): graphics id | building sprite 250 + 5·id | `gameTypes/BuildingType.h`, `nobBaseBuilding` |
| building records: boards and stones | construction cost | `gameData/BuildingConsts.h` `BUILDING_COSTS` |
| building records: size | hut, house, castle, mine | `BuildingConsts.h` `BUILDING_SIZE` |
| building records: worker, product, inputs | each building's job and wares | `BuildingConsts.h` `BLD_WORK_DESC` |
| building records: input spaces, coins | 6 (mines 2, catapult 4), coins 1/2/4/6 | `gameTypes/BuildingTypes.h`, `MilitaryConsts.h` `NUM_GOLDS` |
| building records: soldiers | 2/3/6/9 | `MilitaryConsts.h` `NUM_TROOPS` |
| building records: view radius | military radius + 3, lookout tower 20 | `MilitaryConsts.h` `VISUALRANGE_*` |
| building records: category | civil, storage, military | `BuildingProperties.cpp` |
| `sim/building_types.cpp` `headquartersStartStock` | the headquarters' starting stock | `buildings/nobHQ.cpp` (RttR's are twice the port's) |
| `sim/figures.cpp` job figures and tools | JOBS.BOB figure per job, the tool each job needs | `gameData/JobConsts.cpp` |
| `sim/wares.h` ware pictures | ware sprites and their order | `ingameWindows/iwWares.cpp`, `gameTypes/GoodTypes.h` |
| `render/map_view.cpp` donkeys, smoke, flags | donkey sprites 2000 + 8·dir, smoke 692 + 8·style, soldier flags 3162 | `Loader.cpp`, `buildings/nobUsual.cpp`, `buildings/nobMilitary.cpp` |
| `sim/animals.h` | animal sprites and frames; the map's animal codes | `gameData/AnimalConsts.h`, `world/MapLoader.cpp` |
| `sim/game_production.cpp` | the trees a forester plants; the resource of each mine | `figures/nofForester.cpp`, `world/MapLoader.cpp` |
| `sim/game_attack.cpp` | hit points 3 + rank | `MilitaryConsts.h` `HITPOINTS` |
| `sim/settings.cpp` | distribution groups, transport order | `gameTypes/SettingsTypes.cpp`, `gameData/SettingTypeConv.cpp` |
| `sim/game_statistics.cpp`, `render/statistics_window.cpp` | military strength by rank, the goods statistic's groups | `GamePlayer::CalcStatistics`, `ingameWindows/iwMerchandiseStatistics.cpp` |
| `world/map_objects.cpp` | decorations, trees, granite, fields, fire and ashes sprites | `world/MapLoader.cpp`, `Loader.cpp`, `nodeObjs/noFire.cpp` |
| `world/terrain.cpp` | terrain textures, edge styles and kinds | `data/RTTR/gamedata/world/*.lua` |
| `render/map_view.cpp` `kDoorY` | where a settler going in vanishes behind the door | `gameData/DoorConsts.h` `DOOR_CONSTS` (taken over: the game's own values are not known yet) |
| `src/formats/` | LST, BOB, TXT and map file constants | libsiedler2 `LoadLST.cpp`, `LoadBOB.cpp`, `LoadTXT.cpp`, `ArchivItem_Map*.cpp` |

Where the two differ, S2G_Port follows the original game's own rules (its
timings, walking speeds, territory radii, computer player); RttR has its own
on purpose in several places.
