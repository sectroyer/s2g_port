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
}

}  // namespace s2
