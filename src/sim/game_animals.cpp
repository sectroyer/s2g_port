// SPDX-License-Identifier: GPL-3.0-or-later
// Animals: placement, wandering and the spawner. See docs/rules/animals.md.
#include "sim/game.h"

#include "sim/animals.h"
#include "sim/build_quality.h"

namespace s2 {

namespace {

bool isGrownTreeAt(const World& w, NodePos p) {
    u16 o = w.object(p);
    return (o & 0xFC00) == 0xC400 && ((o >> 4) & 3) == 3 && !(o & 0x08);
}

}  // namespace

u16 Game::addAnimal(NodePos p, int species) {
    u16 id = figures_.spawn(7, FigureJob::Animal, FigureState::Idle, p, {});
    Figure& f = figures_.at(id);
    f.player = 7;  // nature
    f.species = static_cast<u8>(species);
    f.walkDir = static_cast<Dir>(rng_.below(kDirections));
    f.face = static_cast<u8>(*f.walkDir);  // its heading
    return id;
}

// The map's animals (layer 6, the same as the list after the layers).
void Game::placeMapAnimals(const MapFile& map) {
    const Bytes& layer = map.layers[MapFile::Animals];
    for (int y = 0; y < world_.height(); ++y)
        for (int x = 0; x < world_.width(); ++x) {
            std::size_t i = static_cast<std::size_t>(y * world_.width() + x);
            if (i >= layer.size() || layer[i] == 0 || layer[i] >= std::size(kMapAnimalSpecies)) continue;
            int species = kMapAnimalSpecies[layer[i]];
            if (species == 1 && rng_.below(2) == 0) species = 2;
            addAnimal({x, y}, species);
        }
}

// The game's animal step: sometimes a pause, else a random neighbour,
// preferring open land and keeping roughly the same heading.
void Game::animalReady(u16 id, Figure& f) {
    if (f.task & kAnimalDead) return;
    if (f.hunter != kNone) {
        // A hunter waits near it: he shoots, and it stands still. (A hunter
        // gone meanwhile lets it go.)
        const bool his = f.hunter < figures_.all().size() && figures_.all()[f.hunter].used && figures_.all()[f.hunter].hunter == id;
        if (his) {
            hunterShoots(f.hunter, f);
            return;
        }
        f.hunter = kNone;
    }
    if (f.task & kAnimalStanding) {
        if (--f.workTimer > 0) return;
        f.task &= static_cast<u8>(~kAnimalStanding);
    }
    if ((rng_.next() & 7) == 7) {
        f.task |= kAnimalStanding;
        f.workTimer = 10 + static_cast<int>(rng_.below(91));
        return;
    }
    const AnimalSpecies& sp = animalSpecies(f.species);
    const int heading = f.face % kDirections;  // its last step's direction (walkDir is cleared on arrival)
    std::vector<Dir> preferred, fallback;
    for (int d = 0; d < kDirections; ++d) {
        NodePos q = world_.neighbour(f.pos, static_cast<Dir>(d));
        u32 mask = terrainMaskAround(world_, q);
        bool good;
        if (sp.snow) {
            good = (mask & terrain_mask::kAnySnow) != 0;
        } else if (sp.water) {
            good = (mask & terrain_mask::kAllWater) != 0;
        } else {
            if (!nodePassable(world_, q) || (world_.object(q) & 0xC000) == 0x8000 || (world_.object(q) & 0xC000) == kObjectBuilding)
                continue;
            good = (mask & terrain_mask::kAllBuildable) && world_.roads(q) == 0;
            if (!good) {
                fallback.push_back(static_cast<Dir>(d));
                continue;
            }
        }
        if (!good) continue;
        // Turning by one direction is favoured (6 extra chances).
        if (d == (heading + 5) % 6 || d == (heading + 1) % 6)
            for (int k = 0; k < 6; ++k) preferred.push_back(static_cast<Dir>(d));
        preferred.push_back(static_cast<Dir>(d));
        // Deer like the trees: more chances for a grown tree's node.
        if (sp.treeChances && isGrownTreeAt(world_, q))
            for (int k = 0; k < sp.treeChances; ++k) preferred.push_back(static_cast<Dir>(d));
    }
    const std::vector<Dir>& pick = preferred.empty() ? fallback : preferred;
    if (pick.empty()) {
        // Nowhere to go: the animal disappears, as in the game.
        f = Figure{};
        return;
    }
    const Dir step = pick[rng_.below(static_cast<std::uint32_t>(pick.size()))];
    f.face = static_cast<u8>(step);
    figures_.walk(f, step);
}

// Every 8 steps the game looks at the next 16x16 block of the map (blocks run
// over at least 256x256); a block with more than 64 grown trees and fewer
// than 4 huntable animals gets a new one at its first tree.
void Game::spawnAnimals() {
    const int wSpan = std::max(world_.width(), 256), hSpan = std::max(world_.height(), 256);
    spawnY_ %= hSpan;
    spawnX_ = spawnX_ % wSpan + 16;
    if (spawnX_ == wSpan) {
        spawnY_ += 16;
        spawnX_ = 0;
        if (spawnY_ == hSpan) spawnY_ = 0;
    }
    if (spawnX_ >= world_.width() || spawnY_ >= world_.height()) return;
    int trees = 0;
    std::optional<NodePos> first;
    for (int dy = 0; dy < 16; ++dy)
        for (int dx = 0; dx < 16; ++dx) {
            NodePos p = world_.wrap(spawnX_ + dx, spawnY_ + dy);
            if (!isGrownTreeAt(world_, p)) continue;
            ++trees;
            if (!first) first = p;
        }
    if (!first || trees <= 64) return;
    int animals = 0;
    for (const Figure& f : figures_.all()) {
        if (!f.used || f.job != FigureJob::Animal || !animalSpecies(f.species).huntable) continue;
        int dx = ((f.pos.x - spawnX_) % world_.width() + world_.width()) % world_.width();
        int dy = ((f.pos.y - spawnY_) % world_.height() + world_.height()) % world_.height();
        if (dx < 16 && dy < 16) ++animals;
    }
    if (animals < 4) addAnimal(*first, kSpawnSpecies[rng_.below(8)]);
}

}  // namespace s2
