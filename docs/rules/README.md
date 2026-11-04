# Game rules

How the original game behaves, as implemented in `src/sim/`. Each rule is
checked by tests; where shipped data contains precomputed results (e.g. the
building-quality layer of every map), the tests compare against all of it.

| Document | Topic |
|---|---|
| [building_quality.md](building_quality.md) | what may be built on a node |
| [roads.md](roads.md) | flags, road layer, road building |
| [timing.md](timing.md) | game clock and steps per frame |
| [territory.md](territory.md) | owner and influence layers, building radii, spreading |
| [buildings.md](buildings.md) | building objects, types, sprites, drawing states |
| [figures.md](figures.md) | scheduler, figure records, walking, figure drawing, carriers |
| [economy.md](economy.md) | wares at flags, ware graphics, routing, construction |
| [production.md](production.md) | workers, the 48-step production period, work-place search, tree growth |
| [animals.md](animals.md) | animal species, sprites, placement, wandering, spawning, hunter |
| [military.md](military.md) | military buildings, soldiers, occupation |
| [messages.md](messages.md) | the game's letters to the player, the post |
| [ships.md](ships.md) | harbours, seas, ships, sea transport, shipyards, expeditions |
