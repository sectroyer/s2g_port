// SPDX-License-Identifier: GPL-3.0-or-later
// Military buildings and soldiers. See docs/rules/military.md.
#include <cstdlib>
#include "sim/game.h"

#include "sim/build_quality.h"
#include "sim/territory.h"

namespace s2 {

namespace {
constexpr int kSoldierRanks = 5;
}  // namespace

void Game::assignMilitaryRecords() {
    std::vector<bool> taken;
    for (const Building& b : buildings_)
        if (b.used && b.militaryRecord != 0xFFFF) {
            if (b.militaryRecord >= taken.size()) taken.resize(b.militaryRecord + 1u, false);
            taken[b.militaryRecord] = true;
        }
    std::size_t next = 0;
    for (Building& b : buildings_) {
        if (!b.used || !b.finished || !buildingType(b.type).military() || b.militaryRecord != 0xFFFF) continue;
        while (next < taken.size() && taken[next]) ++next;
        b.militaryRecord = static_cast<u16>(next);
        if (next >= taken.size()) taken.resize(next + 1, false);
        taken[next] = true;
    }
}

// A military building's zone (the game's rule): from the nearest military
// building or headquarters of another player on the same land: under 18
// nodes away the border (2), under 24 the centre (1), else inland (0). The
// distance is the game's: the square root of dx² + dy² on the plain
// coordinates, rounded down.
void Game::updateZone(Building& b) {
    const u8 land = landAt({b.pos[0], b.pos[1]});
    // Military buildings count by the owner of their record; headquarters by
    // their player.
    auto recordOwner = [](const Building& x) { return x.recordOwner == 0xFF ? x.player : x.recordOwner; };
    const int me = recordOwner(b);
    int nearest = 1 << 30;
    for (const Building& o : buildings_) {
        if (!o.used || !o.finished) continue;
        if (buildingType(o.type).military() ? recordOwner(o) == me : o.type != kBuildingHeadquarters || o.player == me) continue;
        if (landAt({o.pos[0], o.pos[1]}) != land) continue;
        const std::int64_t dx = o.pos[0] - b.pos[0], dy = o.pos[1] - b.pos[1], n = dx * dx + dy * dy;
        std::int64_t d = 0;
        while ((d + 1) * (d + 1) <= n) ++d;
        nearest = std::min(nearest, static_cast<int>(d));
    }
    b.zone = nearest < 18 ? 2 : nearest < 24 ? 1 : 0;
}

// How many soldiers a military building wants: its capacity times the
// player's occupation setting for its zone, at least one.
int Game::wantedSoldiers(const Building& b) const {
    const int setting = settings(b.player).military[static_cast<std::size_t>(kOccupyInland + std::clamp(b.zone, 0, 2))];
    return std::max(1, buildingType(b.type).soldierCapacity() * setting / 100);
}

// The occupation check (with the promotion round): a building with more
// soldiers than it wants sends the extra ones home (keeping one): the
// strongest when the defence setting asks for weak soldiers, else the
// weakest. Too few are asked for by the dispatch.
void Game::checkOccupation(u16 bi) {
    Building& b = buildings_[bi];
    updateZone(b);
    const int wanted = wantedSoldiers(b);
    int inside = 0;
    for (int n : b.soldiers) inside += n;
    if (wanted >= inside) return;
    int leave = std::min(inside + b.soldiersComing - wanted, inside - 1);
    const bool weakStay = settings(b.player).military[kDefenseStrength] < 50;
    for (; leave > 0; --leave) {
        int rank = -1;
        for (int k = 0; k < kSoldierRanks && rank < 0; ++k) {
            int r = weakStay ? kSoldierRanks - 1 - k : k;
            if (b.soldiers[static_cast<std::size_t>(r)] > 0) rank = r;
        }
        // Out to its flag, then by road to a storehouse within the game's 250
        // (else it is lost).
        const Flag* fl = network_.flag(b.flag);
        if (rank < 0 || !fl) break;
        --b.soldiers[static_cast<std::size_t>(rank)];
        u16 id = figures_.spawn(b.player, static_cast<FigureJob>(kFirstSoldierJob + rank), FigureState::SoldierHome, fl->pos, {});
        sendHome(figures_.at(id), b.flag);
    }
}

// Finished military buildings ask for soldiers up to what they want (see
// wantedSoldiers); the nearest storehouse with soldiers sends them: privates
// first when the defence setting asks for weak soldiers, else generals first.
void Game::requestSoldiers() {
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        Building& b = buildings_[i];
        if (!b.used || !b.finished) continue;
        const BuildingTypeInfo& info = buildingType(b.type);
        if (!info.military()) continue;
        int inside = 0;
        for (int n : b.soldiers) inside += n;
        if (inside + b.soldiersComing + b.defendersOut >= wantedSoldiers(b)) continue;
        // The game asks for privates with the defence setting below 50, else
        // generals: a request (priority 50) in the shared table, counted as
        // coming at once; see servePerson.
        const bool weak = settings(b.player).military[kDefenseStrength] < 50;
        addPersonRequest(static_cast<u16>(i), weak ? kFirstSoldierJob : kFirstSoldierJob + kSoldierRanks - 1);
        ++b.soldiersComing;
    }
}

// A soldier for a military building: the nearest storehouse with any soldier
// sends the rank asked for, or else the nearest it has (the next stronger
// for privates, the next weaker for generals).
bool Game::serveSoldier(const WareRequest& r) {
    Building& b = buildings_[r.building];
    if (!b.used || !b.finished || !buildingType(b.type).military()) return true;  // gone: nothing to send
    u16 storeId = nearestStorehouse(b.player, b.flag, [&](const Building& st) {
        for (int k = 0; k < kSoldierRanks; ++k)
            if (st.stock.people[static_cast<std::size_t>(kFirstSoldierJob + k)] > 0) return true;
        return false;
    }, kRequestReach);
    if (storeId == kNone) {
        notePersonOverseas(b.player, b.flag, kFirstSoldierJob);
        return false;
    }
    Building& store = buildings_[storeId];
    const bool weak = r.job == kFirstSoldierJob;
    int job = r.job;
    while (store.stock.people[static_cast<std::size_t>(job)] <= 0) job += weak ? 1 : -1;
    const Flag* from = network_.flag(store.flag);
    const Flag* to = network_.flag(b.flag);
    if (!from || !to) return false;
    auto path = figures_.pathBetweenFlags(from->pos, to->pos);
    if (!path) return false;
    path->push_back(Dir::NorthWest);
    u16 id = figures_.spawn(b.player, static_cast<FigureJob>(job), FigureState::GoingToWork, from->pos, *path);
    figures_.at(id).building = r.building;
    --store.stock.people[static_cast<std::size_t>(job)];
    return true;
}

void Game::soldierArrived(Building& b, int job) {
    if (b.soldiersComing > 0) --b.soldiersComing;
    int rank = std::clamp(job - kFirstSoldierJob, 0, kSoldierRanks - 1);
    ++b.soldiers[static_cast<std::size_t>(rank)];
    if (!b.occupied) {
        post(b, Notice::MilitaryOccupied);
        b.occupied = true;  // the first soldier: the building claims its land
        b.claimOrder = claimCounter_++;
        updateTerritory(&b);
        resolveLandLoss();  // what the neighbours had on the land taken goes
    }
}

// Land comes from the headquarters, harbours and occupied military buildings.
void Game::updateTerritory(const Building* cause, int spared) {
    std::array<int, 8> before{};
    if (cause)
        for (int y = 0; y < world_.height(); ++y)
            for (int x = 0; x < world_.width(); ++x)
                if (world_.owner({x, y}) < 8) ++before[world_.owner({x, y})];
    std::vector<TerritorySource> sources;
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        const Building& b = buildings_[i];
        if (!b.used) continue;
        if (!b.finished) {
            // A harbour site claims the land right around it (a colony's first land).
            if (b.type == 23) sources.push_back({{b.pos[0], b.pos[1]}, b.player, 1, static_cast<int>(b.claimOrder)});
            continue;
        }
        const BuildingTypeInfo& info = buildingType(b.type);
        if (info.territoryRadius() <= 0) continue;
        if (info.military() && !b.occupied) continue;
        sources.push_back({{b.pos[0], b.pos[1]}, b.player, info.territoryRadius(), static_cast<int>(b.claimOrder)});
    }
    recomputeTerritory(world_, sources);
    updateBuildQualityAll(world_);
    // Neighbours pushed back by the building get the game's letter.
    if (cause) {
        std::array<int, 8> after{};
        for (int y = 0; y < world_.height(); ++y)
            for (int x = 0; x < world_.width(); ++x)
                if (world_.owner({x, y}) < 8) ++after[world_.owner({x, y})];
        for (int p = 0; p < 7; ++p)
            if (p != cause->player && p != spared && after[static_cast<std::size_t>(p)] < before[static_cast<std::size_t>(p)])
                post(p, Notice::LandLost, {cause->pos[0], cause->pos[1]}, cause->type);
    }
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
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        Building& b = buildings_[i];
        if (!b.used || !b.finished || !b.occupied || !buildingType(b.type).military()) continue;
        checkOccupation(static_cast<u16>(i));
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

// Every 240 steps (step + 1 = 0 mod 240), for each player: every storehouse
// gets new helpers, land / 200 / storehouses of them (at least 1), up to 100
// helpers in it; and recruits privates from helpers with a beer, a sword and
// a shield each: the recruits setting's share of what it could.
void Game::recruitRound() {
    std::array<int, 8> land{};
    for (int y = 0; y < world_.height(); ++y)
        for (int x = 0; x < world_.width(); ++x)
            if (int o = world_.owner({x, y}); o >= 0 && o < 7) ++land[static_cast<std::size_t>(o)];
    for (int p = 0; p < 7; ++p) {
        int stores = 0;
        for (const Building& b : buildings_)
            if (isStorehouse(b) && b.player == p) ++stores;
        if (stores == 0) continue;
        const int share = std::max(1, land[static_cast<std::size_t>(p)] / 200 / stores);
        for (Building& b : buildings_) {
            if (!isStorehouse(b) || b.player != p) continue;
            Inventory& s = b.stock;
            int& helpers = s.people[kJobHelper];
            const int fresh = std::max(0, std::min(share, 100 - helpers));
            int n = std::min({s.wares[10], s.wares[28], s.wares[29], helpers});
            n = settings(p).military[kRecruits] * n / 100;
            s.wares[10] -= n, s.wares[28] -= n, s.wares[29] -= n;
            helpers -= n;
            s.people[kFirstSoldierJob] += n;
            helpers += fresh;
        }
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
