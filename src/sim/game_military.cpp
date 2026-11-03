// Military buildings and soldiers. See docs/rules/military.md.
#include "sim/game.h"

#include "sim/build_quality.h"
#include "sim/territory.h"

namespace s2 {

namespace {
constexpr int kFirstSoldierJob = 22;  // private; 23..26 the higher ranks
constexpr int kSoldierRanks = 5;
}  // namespace

// Finished military buildings ask for soldiers up to their capacity; the
// nearest storehouse with soldiers sends them, lowest rank first.
void Game::requestSoldiers() {
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        Building& b = buildings_[i];
        if (!b.used || !b.finished) continue;
        const BuildingTypeInfo& info = buildingType(b.type);
        if (!info.military()) continue;
        int inside = 0;
        for (int n : b.soldiers) inside += n;
        if (inside + b.soldiersComing + b.defendersOut >= info.soldierCapacity()) continue;
        u16 storeId = nearestStorehouse(b.player, b.flag, [](const Building& st) {
            for (int r = 0; r < kSoldierRanks; ++r)
                if (st.stock.people[static_cast<std::size_t>(kFirstSoldierJob + r)] > 0) return true;
            return false;
        });
        if (storeId == kNone) continue;
        Building& store = buildings_[storeId];
        int job = kFirstSoldierJob;
        while (store.stock.people[static_cast<std::size_t>(job)] <= 0) ++job;
        const Flag* from = network_.flag(store.flag);
        const Flag* to = network_.flag(b.flag);
        if (!from || !to) continue;
        auto path = figures_.pathBetweenFlags(from->pos, to->pos);
        if (!path) continue;
        path->push_back(Dir::NorthWest);
        u16 id = figures_.spawn(b.player, static_cast<FigureJob>(job), FigureState::GoingToWork, from->pos, *path);
        figures_.at(id).building = static_cast<u16>(i);
        --store.stock.people[static_cast<std::size_t>(job)];
        ++b.soldiersComing;
    }
}

void Game::soldierArrived(Building& b, int job) {
    if (b.soldiersComing > 0) --b.soldiersComing;
    int rank = std::clamp(job - kFirstSoldierJob, 0, kSoldierRanks - 1);
    ++b.soldiers[static_cast<std::size_t>(rank)];
    if (!b.occupied) {
        b.occupied = true;  // the first soldier: the building claims its land
        updateTerritory();
    }
}

// Land comes from the headquarters, harbours and occupied military buildings.
void Game::updateTerritory() {
    std::vector<TerritorySource> sources;
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        const Building& b = buildings_[i];
        if (!b.used || !b.finished) continue;
        const BuildingTypeInfo& info = buildingType(b.type);
        if (info.territoryRadius() <= 0) continue;
        if (info.military() && !b.occupied) continue;
        sources.push_back({{b.pos[0], b.pos[1]}, b.player, info.territoryRadius(), static_cast<int>(i)});
    }
    recomputeTerritory(world_, sources);
    updateBuildQualityAll(world_);
    // Buildings that claim land also look around (view radius, byte 19).
    for (const Building& b : buildings_)
        if (b.used && b.finished && buildingType(b.type).viewRadius() > 0 && (!buildingType(b.type).military() || b.occupied))
            reveal({b.pos[0], b.pos[1]}, buildingType(b.type).viewRadius(), b.player);
}

void Game::reveal(NodePos c, int radius, int player) {
    if (player < 0 || player > 1) return;
    // Rings around the centre, like the game's ring walk.
    NodePos p = world_.wrap(c.x, c.y);
    world_.setSeen(p, player);
    for (int i = 1; i <= radius; ++i) {
        p = world_.neighbour(p, Dir::NorthWest);
        for (int d = 0; d < kDirections; ++d)
            for (int k = 0; k < i; ++k) {
                p = world_.neighbour(p, static_cast<Dir>(d));
                world_.setSeen(p, player);
            }
    }
}

// Every 32 steps: an occupied military building whose counter is past 20
// promotes one soldier of every rank below general (highest first, so none
// moves up twice) for one gold coin.
void Game::promoteSoldiers() {
    for (Building& b : buildings_) {
        if (!b.used || !b.finished || !b.occupied || !buildingType(b.type).military()) continue;
        if (b.promotionCounter <= 20) continue;
        b.promotionCounter = 0;
        const BuildingTypeInfo& info = buildingType(b.type);
        std::size_t coinSlot = 4;
        for (std::size_t k = 0; k < 4; ++k)
            if (info.input(static_cast<int>(k)) == 15) coinSlot = k;
        if (coinSlot == 4 || b.inputs[coinSlot] <= 0) continue;
        bool promoted = false;
        for (int r = 3; r >= 0; --r)
            if (b.soldiers[static_cast<std::size_t>(r)] > 0) {
                --b.soldiers[static_cast<std::size_t>(r)];
                ++b.soldiers[static_cast<std::size_t>(r + 1)];
                promoted = true;
            }
        if (promoted) --b.inputs[coinSlot];
    }
}

// The world sweep's first part, one row per step: fires burn down and turn
// into ashes, ashes disappear.
void Game::burnSweep() {
    int y = burnRow_;
    burnRow_ = (burnRow_ + 1) & 0xFF;
    if (y >= world_.height()) return;
    for (int x = 0; x < world_.width(); ++x) {
        NodePos p{x, y};
        u16 o = world_.object(p);
        // Stumps and other short-lived objects (class 0x14): two sweeps, then gone.
        if ((o & 0xFC00) == 0xD400) {
            if (o & 0x0380) world_.setObject(p, static_cast<u16>(o - 0x80));
            else if ((o & 0x7F) == 47) world_.setObject(p, 0xD7B0);
            else world_.setObject(p, 0), updateBuildQualityNeighbourhood(world_, p);
            continue;
        }
        u16 cls = o & 0xFC00;
        if (cls != 0xDC00 && cls != 0xE000) continue;
        if (o & 0x1F) {
            world_.setObject(p, static_cast<u16>(o - 1));
        } else if (cls == 0xDC00) {
            world_.setObject(p, static_cast<u16>(0xE002 | (o & 0x0300)));  // ashes
        } else {
            world_.setObject(p, 0);
            updateBuildQualityNeighbourhood(world_, p);
        }
    }
}

}  // namespace s2
