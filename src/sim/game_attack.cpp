// Attacks and fights. See docs/rules/military.md.
#include "sim/game.h"

#include "sim/build_quality.h"

#include <algorithm>

namespace s2 {

namespace {

constexpr int kFirstSoldierJob = 22;

int rankOf(const Figure& f) { return std::clamp(static_cast<int>(f.job) - kFirstSoldierJob, 0, 4); }

// Distance on the wrapping map, roughly in nodes.
int mapDistance(const World& w, NodePos a, NodePos b) {
    int dx = std::abs(a.x - b.x), dy = std::abs(a.y - b.y);
    dx = std::min(dx, w.width() - dx);
    dy = std::min(dy, w.height() - dy);
    return std::max(dx, dy);
}

}  // namespace

// Soldiers leave the attacker's military buildings (keeping one in each) and
// the headquarters near the target, and walk off-road to the target's flag.
void Game::attack(const cmd::Attack& a) {
    NodePos tp = world_.wrap(a.target.x, a.target.y);
    u16 word = world_.object(tp);
    if ((word & 0xC000) != kObjectBuilding) return;
    u16 targetId = word & 0x3FFF;
    if (targetId >= buildings_.size()) return;
    const Building& target = buildings_[targetId];
    if (!target.used || !target.finished || target.player == a.player) return;
    if (!buildingType(target.type).military() && target.type != kBuildingHeadquarters) return;
    const Flag* targetFlag = network_.flag(target.flag);
    if (!targetFlag) return;
    int left = a.soldiers;
    for (std::size_t i = 0; i < buildings_.size() && left > 0; ++i) {
        Building& b = buildings_[i];
        if (!b.used || !b.finished || b.player != a.player) continue;
        const bool hq = b.type == kBuildingHeadquarters;
        if (!hq && !buildingType(b.type).military()) continue;
        if (mapDistance(world_, {b.pos[0], b.pos[1]}, tp) > kAttackRange) continue;
        const Flag* from = network_.flag(b.flag);
        if (!from) continue;
        for (;;) {
            if (left <= 0) break;
            // Strongest first; a military building keeps one soldier.
            int rank = -1, inside = 0;
            for (int r = 4; r >= 0; --r) {
                int n = hq ? b.stock.people[static_cast<std::size_t>(kFirstSoldierJob + r)] : b.soldiers[static_cast<std::size_t>(r)];
                inside += n;
                if (n > 0 && rank < 0) rank = r;
            }
            if (rank < 0 || (!hq && inside <= 1)) break;
            auto path = offRoadPath(from->pos, targetFlag->pos, 60);
            if (!path) break;
            std::vector<Dir> steps{Dir::SouthEast};
            steps.insert(steps.end(), path->begin(), path->end());
            u16 id = figures_.spawn(a.player, static_cast<FigureJob>(kFirstSoldierJob + rank), FigureState::Attacking,
                                    {b.pos[0], b.pos[1]}, steps);
            Figure& f = figures_.at(id);
            f.building = targetId;
            f.hp = kFirstSoldierJob + rank - 19;  // 3 (private) .. 7 (general)
            if (hq) --b.stock.people[static_cast<std::size_t>(kFirstSoldierJob + rank)];
            else --b.soldiers[static_cast<std::size_t>(rank)];
            --left;
        }
    }
}

void Game::sendSoldierHome(Figure& f) {
    f.state = FigureState::SoldierHome;
    f.hunter = kNone;
    u16 home = kNone;
    for (std::size_t i = 0; i < buildings_.size() && home == kNone; ++i)
        if (isStorehouse(buildings_[i]) && buildings_[i].player == f.player) home = static_cast<u16>(i);
    f.building = home;
    std::vector<Dir> steps;
    if (home != kNone)
        if (const Flag* fl = network_.flag(buildings_[home].flag))
            if (auto p = offRoadPath(f.pos, fl->pos, 120)) steps = *p;
    steps.push_back(Dir::NorthWest);
    figures_.go(f, steps);
}

void Game::soldierReady(u16 id, Figure& f) {
    switch (f.state) {
        case FigureState::SoldierHome: {
            if (f.building < buildings_.size() && buildings_[f.building].used && buildings_[f.building].player == f.player)
                ++buildings_[f.building].stock.people[static_cast<std::size_t>(f.job)];
            f = Figure{};
            return;
        }
        case FigureState::Defending: {
            // Stepped out to the flag: wait for the attacker there; a winner goes back in.
            if (f.hunter == kNone) {
                if (f.building < buildings_.size() && buildings_[f.building].used && buildings_[f.building].player == f.player) {
                    Building& b = buildings_[f.building];
                    if (b.defendersOut > 0) --b.defendersOut;
                    if (b.type == kBuildingHeadquarters) ++b.stock.people[static_cast<std::size_t>(f.job)];
                    else ++b.soldiers[static_cast<std::size_t>(rankOf(f))];
                }
                f = Figure{};
            }
            return;
        }
        case FigureState::Fighting: fightRound(id, f); return;
        case FigureState::Attacking: break;
        default: return;
    }
    // An attacker at the target's flag (or still walking: then not ready).
    if (f.building >= buildings_.size() || !buildings_[f.building].used || buildings_[f.building].player == f.player) {
        sendSoldierHome(f);
        return;
    }
    Building& target = buildings_[f.building];
    // Someone else is fighting here already: wait.
    for (const Figure& o : figures_.all())
        if (o.used && &o != &f && o.state == FigureState::Fighting && o.building == f.building && o.player == f.player) return;
    for (const Figure& o : figures_.all())
        if (o.used && o.state == FigureState::Defending && o.building == f.building && o.hunter == kNone) return;
    // A defender comes out: the strongest inside.
    int rank = -1;
    const bool hq = target.type == kBuildingHeadquarters;
    for (int r = 4; r >= 0 && rank < 0; --r) {
        int n = hq ? target.stock.people[static_cast<std::size_t>(kFirstSoldierJob + r)] : target.soldiers[static_cast<std::size_t>(r)];
        if (n > 0) rank = r;
    }
    if (rank < 0) {
        captureBuilding(f.building, f);
        return;
    }
    if (hq) --target.stock.people[static_cast<std::size_t>(kFirstSoldierJob + rank)];
    else --target.soldiers[static_cast<std::size_t>(rank)];
    ++target.defendersOut;
    u16 did = figures_.spawn(target.player, static_cast<FigureJob>(kFirstSoldierJob + rank), FigureState::Defending,
                             {target.pos[0], target.pos[1]}, {Dir::SouthEast});
    Figure& d = figures_.at(did);
    Figure& a = figures_.at(id);  // spawn may have moved the figure table
    d.building = a.building;
    d.hp = kFirstSoldierJob + rank - 19;
    d.hunter = id;
    a.hunter = did;
    a.state = FigureState::Fighting;
    a.workTimer = kFightRoundSteps + 8;  // the defender steps out first
    a.task = 0;                          // round counter: even = attacker strikes
}

// One round every few steps: the striker's blow against the other (the game's
// odds), a hit costs one hit point, the loser of the last point dies.
void Game::fightRound(u16 id, Figure& f) {
    if (--f.workTimer > 0) return;
    f.workTimer = kFightRoundSteps;
    if (f.hunter >= figures_.all().size() || !figures_.all()[f.hunter].used) {
        f.state = FigureState::Attacking;
        f.hunter = kNone;
        return;
    }
    Figure& d = figures_.at(f.hunter);
    Figure& striker = (f.task & 1) ? d : f;
    Figure& other = (f.task & 1) ? f : d;
    ++f.task;
    const int attackValue = (static_cast<int>(striker.job) - 21) * 10 + 60;
    const int defendValue = (static_cast<int>(other.job) - 21) * 10 + 60;
    if (attackValue <= static_cast<int>(rng_.below(131))) return;  // missed
    if (defendValue > static_cast<int>(rng_.below(161))) return;   // blocked
    if (--other.hp > 0) return;
    // `other` falls.
    const bool attackerWon = &other == &d;
    if (attackerWon) {
        if (d.building < buildings_.size() && buildings_[d.building].defendersOut > 0) --buildings_[d.building].defendersOut;
        d = Figure{};
        f.hunter = kNone;
        f.state = FigureState::Attacking;  // at the flag again: next defender or the building
    } else {
        d.hunter = kNone;  // the defender goes back in
        figures_.walk(d, Dir::NorthWest);
        (void)id;
        f = Figure{};
    }
}

void Game::destroyBuilding(u16 id) {
    Building& b = buildings_[id];
    if (!b.used) return;
    NodePos p{b.pos[0], b.pos[1]};
    // It burns: fire for 5 sweeps (small for huts and mines, big otherwise),
    // then ashes for 2, then nothing.
    int size = buildingType(b.type).size();
    u16 fire = static_cast<u16>(0xDC05 | ((size == 2 || size == 4) ? 1 : 0) << 8);
    if ((world_.object(p) & 0xC000) == kObjectBuilding) world_.setObject(p, fire);
    b.used = false;
    updateBuildQualityNeighbourhood(world_, p);
}

// No defender left: the attacker walks in. A military building changes hands
// (its roads go); a headquarters is destroyed. Then land is recomputed and
// whatever lies on land a player lost is removed.
void Game::captureBuilding(u16 id, Figure& winner) {
    Building& b = buildings_[id];
    if (b.type == kBuildingHeadquarters) {
        destroyBuilding(id);
        sendSoldierHome(winner);
    } else {
        b.player = winner.player;
        b.soldiers = {};
        b.soldiers[static_cast<std::size_t>(rankOf(winner))] = 1;
        b.soldiersComing = 0;
        b.defendersOut = 0;
        b.occupied = true;
        network_.takeOverFlag(b.flag, winner.player);
        winner = Figure{};
    }
    updateTerritory();
    resolveLandLoss();
}

void Game::resolveLandLoss() {
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        const Building& b = buildings_[i];
        if (b.used && world_.owner({b.pos[0], b.pos[1]}) != b.player) destroyBuilding(static_cast<u16>(i));
    }
    for (std::size_t i = 0; i < network_.flagCount(); ++i) {
        const Flag* fl = network_.flag(static_cast<u16>(i));
        if (!fl || world_.owner(fl->pos) == fl->player) continue;
        for (Ware& w : wares_)
            if (w.used && w.flag == i) w = Ware{};
        network_.removeFlag(static_cast<u16>(i));
    }
    updateBuildQualityAll(world_);
}

}  // namespace s2
