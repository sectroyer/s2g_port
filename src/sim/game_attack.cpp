// SPDX-License-Identifier: GPL-3.0-or-later
// Attacks and fights. See docs/rules/military.md.
#include "sim/game.h"

#include "core/exe_tables.h"
#include "sim/build_quality.h"
#include "sim/roads.h"

#include <algorithm>

namespace s2 {

namespace {

// The game's ring walk: the nodes exactly `r` steps from `centre`, from the
// corner `r` steps north-west, each looked at before the next step (east,
// south-east, south-west, west, north-west, north-east, `r` steps each).
template <typename F>
void walkRing(const World& w, NodePos centre, int r, F&& f) {
    NodePos p = centre;
    for (int i = 0; i < r; ++i) p = w.neighbour(p, Dir::NorthWest);
    for (int d = 0; d < kDirections; ++d)
        for (int k = 0; k < r; ++k) {
            f(p);
            p = w.neighbour(p, static_cast<Dir>(d));
        }
}

}  // namespace


namespace {


int rankOf(const Figure& f) { return std::clamp(static_cast<int>(f.job) - kFirstSoldierJob, 0, 4); }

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
    if (!target.used || !target.finished || friends(target.player, a.player)) return;
    if (!buildingType(target.type).military() && target.type != kBuildingHeadquarters) return;
    const Flag* targetFlag = network_.flag(target.flag);
    if (!targetFlag) return;
    // The attacker's occupied military buildings in rings 2..47 around the
    // target, nearest first.
    std::vector<std::size_t> from;
    for (int r = 2; r <= kAttackRange; ++r)
        walkRing(world_, tp, r, [&](NodePos q) {
            const u16 o = world_.object(q);
            if ((o & 0xC000) != kObjectBuilding || (o & 0x3FFF) >= buildings_.size()) return;
            const Building& b = buildings_[o & 0x3FFF];
            if (b.used && b.finished && b.occupied && b.player == a.player && buildingType(b.type).military() &&
                std::find(from.begin(), from.end(), o & 0x3FFF) == from.end())  // (a small map's rings come round again)
                from.push_back(o & 0x3FFF);
        });
    int left = a.soldiers;
    for (std::size_t i : from) {
        if (left <= 0) break;
        Building& b = buildings_[i];
        const Flag* fl = network_.flag(b.flag);
        if (!fl) continue;
        int inside = 0;
        for (int n : b.soldiers) inside += n;
        // Each building gives the attackers setting's share of its soldiers but one.
        int quota = inside < 2 ? 0 : (inside - 1) * settings(a.player).military[kAttackers] / 100;
        for (; quota > 0 && left > 0; --quota) {
            int rank = -1;
            for (int k = 0; k < 5 && rank < 0; ++k) {
                int r = a.strong ? 4 - k : k;
                if (b.soldiers[static_cast<std::size_t>(r)] > 0) rank = r;
            }
            if (rank < 0) break;
            auto path = offRoadPath(fl->pos, targetFlag->pos, 120);
            if (!path) break;
            // To the node before the target's flag; it steps on when the flag is free.
            if (!path->empty()) path->pop_back();
            std::vector<Dir> steps{Dir::SouthEast};
            steps.insert(steps.end(), path->begin(), path->end());
            u16 id = figures_.spawn(a.player, static_cast<FigureJob>(kFirstSoldierJob + rank), FigureState::Attacking,
                                    {b.pos[0], b.pos[1]}, steps);
            Figure& f = figures_.at(id);
            f.building = targetId;
            f.home = static_cast<u16>(i);
            f.hp = kFirstSoldierJob + rank - 19;  // 3 (private) .. 7 (general)
            --b.soldiers[static_cast<std::size_t>(rank)];
            --left;
        }
    }
}

// The game's count for an attack (the attack window, the computer players):
// none when the target stands farther from its land's border than its own
// radius (in rings, up to 19); else, over the player's military buildings on
// the same land within 42 (straight line) with two or more soldiers inside,
// (inside - 1) x the attackers setting / 100, weighted by min(42, 55 - d) / 42.
int Game::attackersAvailable(int player, NodePos target) const {
    const NodePos tp = world_.wrap(target.x, target.y);
    const u16 to = world_.object(tp);
    if ((to & 0xC000) != kObjectBuilding || (to & 0x3FFF) >= buildings_.size()) return 0;
    const Building& tb = buildings_[to & 0x3FFF];
    int border = 1;
    for (bool found = false; border < 20 && !found; ++border)
        walkRing(world_, tp, border, [&](NodePos q) { found |= (world_.influence(q) & 0x70) != 0; });  // border edges
    if (border - 1 > buildingType(tb.type).territoryRadius()) return 0;
    const u8 land = landAt(tp);
    int n = 0;
    for (const Building& b : buildings_) {
        if (!b.used || !b.finished || !b.occupied || b.player != player || !buildingType(b.type).military()) continue;
        if (landAt({b.pos[0], b.pos[1]}) != land) continue;
        const std::int64_t dx = b.pos[0] - tp.x, dy = b.pos[1] - tp.y, sq = dx * dx + dy * dy;
        int d = 0;
        while (static_cast<std::int64_t>(d + 1) * (d + 1) <= sq) ++d;
        if (d > 42) continue;
        int inside = 0;
        for (int k : b.soldiers) inside += k;
        if (inside < 2) continue;
        const int weight = std::min(42, 55 - d);
        n += (inside - 1) * settings(player).military[kAttackers] * weight / 4200;
    }
    return n & 0xFF;
}

// Defenders that come out to meet attackers (every 2 steps): an attacker
// coming within 10 nodes of its target's flag is looked out for once. The
// target sends one of its soldiers to meet it, or else the first building
// of the defender in rings 2..11 around the target that can. A building can
// when it is a storehouse with soldiers, or a military building with two or
// more inside (one stays), and the defenders setting's chance allows; the
// defence strength setting picks the weakest or the strongest. The attacker
// stops and waits for the interceptor; whoever wins goes on (the attacker to
// its target, the interceptor home).
namespace {

// A soldier walking off-road gets a new way: after the step it is on, when
// it is walking.
void setPath(Figures& figures, Figure& f, const std::vector<Dir>& path) {
    if (f.distance > 0) f.path.assign(path.begin(), path.end());
    else figures.go(f, path);
}

}  // namespace

// Soldiers out in the field (the game's rule, every node a soldier walks
// onto): an attacker not yet met, or an interceptor chasing one, looks at its
// node and the six around it for an enemy soldier of the same kind that has
// no opponent either. The one found walks onto the other's node and the two
// fight there. Interceptors: once, when an attacker comes within 10 nodes of
// its target's flag, the target (or a building around it) sends a soldier
// out to meet it; the attacker walks on.
bool Game::freeInField(const Figure& f) const {
    if (!f.used || f.hunter != kNone) return false;
    if (f.state == FigureState::Attacking) return true;
    return f.state == FigureState::Defending && f.species == 2 && f.target >= 0;
}

void Game::throwOffEnemyCarriers(NodePos q, int player) {
    q = world_.wrap(q.x, q.y);
    for (std::size_t i = 0; i < figures_.all().size(); ++i) {
        Figure& c = figures_.at(static_cast<u16>(i));
        if (!c.used || c.state != FigureState::OnRoad || !(c.pos == q) || friends(c.player, player)) continue;
        if (c.job != FigureJob::Carrier && c.job != FigureJob::Donkey) continue;
        if (c.job == FigureJob::Donkey)
            if (Road* r = network_.mutableRoad(c.road); r && r->donkey == i) r->donkey = kNone, r->donkeyOnTheWay = false;
        becomeLost(c);
    }
}

bool Game::soldierMayEnter(Figure& f, NodePos q, std::unordered_set<int>& soldierAt) {
    const bool fieldSoldier = f.state == FigureState::Attacking || (f.state == FigureState::Defending && f.species == 2);
    if (!fieldSoldier || f.job < static_cast<FigureJob>(kFirstSoldierJob) || f.job > static_cast<FigureJob>(kFirstSoldierJob + 4)) return true;
    q = world_.wrap(q.x, q.y);
    const int key = q.y * world_.width() + q.x;
    // To its opponent it may.
    const bool toOpponent = f.hunter < figures_.all().size() && figures_.all()[f.hunter].used && figures_.all()[f.hunter].pos == q;
    if (toOpponent || !soldierAt.count(key)) {
        f.blocked = 0;
        soldierAt.insert(key);
        throwOffEnemyCarriers(q, f.player);  // the game's: enemy carriers there leave their road
        return true;
    }
    // Taken: it waits; after 20 steps it takes another way round the soldiers.
    if (++f.blocked == 20) {
        NodePos to = f.pos;
        for (Dir d : f.path) to = world_.neighbour(to, d);
        auto p = offRoadPath(f.pos, to, 120, [&](NodePos n) { return soldierAt.count(n.y * world_.width() + n.x) > 0; });
        if (p && !p->empty()) {
            f.path.assign(p->begin(), p->end());
            return false;
        }
    }
    // (The port's own guard: never stuck for good.)
    if (f.blocked >= 60) {
        f.blocked = 0;
        soldierAt.insert(key);
        return true;
    }
    return false;
}

void Game::fieldMeetings() {
    // Every step, for each soldier free in the field that walked onto a node
    // (as the game looks on every node a soldier walks onto).
    const std::vector<u16> walked = figures_.walkedOnto();
    for (u16 wi : walked) {
        const std::size_t i = wi;
        if (i >= figures_.all().size() || !freeInField(figures_.all()[i])) continue;
        const NodePos at = figures_.all()[i].pos;
        const int player = figures_.all()[i].player;
        std::optional<std::size_t> other;
        for (int r = -1; r < kDirections && !other; ++r) {
            const NodePos q = r < 0 ? at : world_.neighbour(at, static_cast<Dir>(r));
            for (std::size_t j = 0; j < figures_.all().size() && !other; ++j) {
                const Figure& o = figures_.all()[j];
                if (j != i && !friends(o.player, player) && o.pos == q && freeInField(o)) other = j;
            }
        }
        if (!other) continue;
        // The one that found the other (x) stops and waits; the one found
        // (y) walks onto its node and, as in the game, fights as side 0 and
        // strikes first.
        throwOffEnemyCarriers(figures_.all()[i].pos, figures_.all()[i].player);
        throwOffEnemyCarriers(figures_.all()[*other].pos, figures_.all()[*other].player);
        Figure& x = figures_.at(static_cast<u16>(i));
        Figure& y = figures_.at(static_cast<u16>(*other));
        x.path.clear();  // stops after its step and waits
        x.hunter = static_cast<u16>(*other);
        x.task = x.state == FigureState::Attacking ? kFieldAttacker : 0;
        x.state = FigureState::Defending;
        y.hunter = static_cast<u16>(i);
        y.state = FigureState::Fighting;
        y.workTimer = kFightRoundSteps;
        y.task = 0;
        std::vector<Dir> step;
        for (int d = 0; d < kDirections; ++d)
            if (world_.neighbour(y.pos, static_cast<Dir>(d)) == x.pos) step.push_back(static_cast<Dir>(d));
        step.resize(std::min<std::size_t>(step.size(), 1));
        setPath(figures_, y, step);
    }
}

void Game::interceptAttackers() {
    // Interceptors follow the attacker they were sent for one node at a time
    // (interceptorStep, each time they arrive at a node).
    // New interceptors.
    for (std::size_t i = 0; i < figures_.all().size(); ++i) {
        Figure& a = figures_.at(static_cast<u16>(i));
        if (!a.used || a.state != FigureState::Attacking || a.species != 0 || a.path.empty()) continue;
        if (a.building >= buildings_.size() || !buildings_[a.building].used || buildings_[a.building].player == a.player) continue;
        const Building& target = buildings_[a.building];
        const Flag* tf = network_.flag(target.flag);
        if (!tf || world_.distance(a.pos, tf->pos) >= 10) continue;
        a.species = 1;
        const int defender = target.player;
        // The target first, then the rings around it.
        std::vector<u16> candidates{a.building};
        for (int r = 2; r < 12; ++r)
            walkRing(world_, {target.pos[0], target.pos[1]}, r, [&](NodePos q) {
                if (world_.owner(q) != defender) return;
                const u16 o = world_.object(q);
                if ((o & 0xC000) == kObjectBuilding && (o & 0x3FFF) < buildings_.size()) candidates.push_back(o & 0x3FFF);
            });
        for (u16 bi : candidates) {
            Building& b = buildings_[bi];
            if (!b.used || !b.finished || b.player != defender) continue;
            const bool store = isStorehouse(b);
            if (!store && !(buildingType(b.type).military() && b.occupied)) continue;
            int inside = 0;
            for (int r = 0; r < 5; ++r) inside += store ? b.stock.people[static_cast<std::size_t>(kFirstSoldierJob + r)] : b.soldiers[static_cast<std::size_t>(r)];
            if (store ? inside < 1 : inside < 2) continue;
            if (static_cast<int>(rng_.below(101)) > settings(defender).military[kDefenders]) continue;
            const bool weak = settings(defender).military[kDefenseStrength] < 50;
            int rank = -1;
            for (int k = 0; k < 5 && rank < 0; ++k) {
                const int r = weak ? k : 4 - k;
                if ((store ? b.stock.people[static_cast<std::size_t>(kFirstSoldierJob + r)] : b.soldiers[static_cast<std::size_t>(r)]) > 0) rank = r;
            }
            const Flag* home = network_.flag(b.flag);
            if (rank < 0 || !home) continue;
            auto path = offRoadPath(home->pos, a.pos, 40);
            if (!path) continue;
            if (store) --b.stock.people[static_cast<std::size_t>(kFirstSoldierJob + rank)];
            else --b.soldiers[static_cast<std::size_t>(rank)];
            ++b.defendersOut;
            std::vector<Dir> steps{Dir::SouthEast};
            steps.insert(steps.end(), path->begin(), path->end());
            const NodePos from{b.pos[0], b.pos[1]};
            const u16 did = figures_.spawn(defender, static_cast<FigureJob>(kFirstSoldierJob + rank), FigureState::Defending, from, steps);
            Figure& d = figures_.at(did);
            d.building = bi;
            d.hp = kFirstSoldierJob + rank - 19;
            d.species = 2;
            d.target = static_cast<int>(i);
            break;
        }
    }
}

// An interceptor with nothing (more) to do walks back into its building.
// An attacker of this defender's building, not yet fighting, at the flag or
// next to it.
bool Game::flagTaken(const Figure& f, const Flag& tf) const {
    for (const Figure& o : figures_.all()) {
        if (!o.used || &o == &f) continue;
        // A defender that won waits there: free to be fought.
        if (o.state == FigureState::Defending && o.building == f.building && o.hunter == kNone && o.target == kWaitingAtFlag) continue;
        if (o.pos == tf.pos && (o.job >= static_cast<FigureJob>(kFirstSoldierJob) && o.job <= static_cast<FigureJob>(kFirstSoldierJob + 4))) return true;
        if (o.state == FigureState::Fighting && o.building == f.building && o.player == f.player) return true;
        if (o.state == FigureState::Defending && o.building == f.building && o.hunter == kNone && o.target != kWaitingAtFlag) return true;
    }
    return false;
}

bool Game::attackerNear(const Figure& d) const {
    for (const Figure& o : figures_.all()) {
        if (!o.used || o.state != FigureState::Attacking || o.building != d.building || o.player == d.player || o.hunter != kNone) continue;
        if (o.pos == d.pos) return true;
        for (int k = 0; k < kDirections; ++k)
            if (world_.neighbour(d.pos, static_cast<Dir>(k)) == o.pos) return true;
    }
    return false;
}

// An interceptor at a node, after its attacker (the game's chase): one step
// toward it, trying the direction straight at it, then d+1, d+4, d+3, d+2,
// d+5. With its attacker gone it takes another free attacker within 8
// nodes, or goes home.
void Game::interceptorStep(Figure& f) {
    const Figure* t = static_cast<std::size_t>(f.target) < figures_.all().size() ? &figures_.all()[static_cast<std::size_t>(f.target)] : nullptr;
    if (!t || !t->used || !freeInField(*t) || friends(t->player, f.player) || t->state != FigureState::Attacking) {
        int best = 9, pick = -1;
        for (std::size_t j = 0; j < figures_.all().size(); ++j) {
            const Figure& o = figures_.all()[j];
            if (!o.used || o.state != FigureState::Attacking || !freeInField(o) || friends(o.player, f.player)) continue;
            const int d = world_.distance(o.pos, f.pos);
            if (d < best) best = d, pick = static_cast<int>(j);
        }
        if (pick < 0) {
            interceptorHome(f);
            return;
        }
        f.target = pick;
        t = &figures_.all()[static_cast<std::size_t>(pick)];
    }
    if (t->pos == f.pos) return;  // the meeting check pairs them
    int straight = 0, nearest = 1 << 30;
    for (int d = 0; d < kDirections; ++d) {
        const int dist = world_.distance(world_.neighbour(f.pos, static_cast<Dir>(d)), t->pos);
        if (dist < nearest) nearest = dist, straight = d;
    }
    static constexpr int kTry[6] = {0, 1, 4, 3, 2, 5};
    for (int k : kTry) {
        const Dir dir = static_cast<Dir>((straight + k) % kDirections);
        const NodePos q = world_.neighbour(f.pos, dir);
        if (!nodePassable(world_, q) || !landStepPossible(world_, f.pos, dir)) continue;
        if ((world_.object(q) & 0xC000) == kObjectBuilding) continue;
        figures_.walk(f, dir);
        return;
    }
    interceptorHome(f);
}

void Game::interceptorHome(Figure& f) {
    f.target = -1;
    f.hunter = kNone;
    f.state = FigureState::Defending;
    f.animating = false;
    std::vector<Dir> steps;
    if (f.building < buildings_.size())
        if (const Flag* fl = network_.flag(buildings_[f.building].flag))
            if (auto p = offRoadPath(f.pos, fl->pos, 60)) steps = *p;
    steps.push_back(Dir::NorthWest);
    setPath(figures_, f, steps);
}

void Game::sendSoldierHome(Figure& f) {
    f.state = FigureState::SoldierHome;
    f.hunter = kNone;
    // Its own building (the military building or storehouse it came from), as
    // in the game; without one it is lost.
    u16 home = kNone;
    if (f.home < buildings_.size() && buildings_[f.home].used && buildings_[f.home].finished && buildings_[f.home].player == f.player &&
        (buildingType(buildings_[f.home].type).military() || isStorehouse(buildings_[f.home])))
        home = f.home;
    if (home == kNone) return becomeLost(f);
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
            if (f.building < buildings_.size() && buildings_[f.building].used && buildings_[f.building].player == f.player) {
                Building& h = buildings_[f.building];
                if (buildingType(h.type).military()) ++h.soldiers[static_cast<std::size_t>(rankOf(f))];
                else ++h.stock.people[static_cast<std::size_t>(f.job)];
            }
            f = Figure{};
            return;
        }
        case FigureState::Defending: {
            // An interceptor at the end of its way: on after its attacker.
            if (f.hunter == kNone && f.species == 2 && f.target >= 0) {
                interceptorStep(f);
                return;
            }
            // A defender that won at the flag stays while an attacker of its
            // building is near (the game: it fights the next one with what
            // hit points it has left); else it goes back in.
            if (f.hunter == kNone && f.target == kWaitingAtFlag) {
                if (attackerNear(f)) return;
                f.target = -1;
                figures_.walk(f, Dir::NorthWest);
                return;
            }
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
        case FigureState::Dying: {
            if (f.animating) {
                AnimStep st = advanceAnimation(*animations_, f.animIndex, f.animBack);
                if (st.sound) soundEvents_.push_back({st.sound, f.pos});
                if (!st.ended) return;
            } else if (--f.workTimer > 0) {
                return;
            }
            // It leaves its remains on an empty node (the game's object
            // 0xD7AF, map sprite 547), which fade away like a stump.
            if (const NodePos at = f.pos; world_.object(at) == 0) {
                world_.setObject(at, 0xD7AF);
                updateBuildQualityNeighbourhood(world_, at);
            }
            f = Figure{};
            return;
        }
        case FigureState::Attacking: break;
        default: return;
    }
    // An attacker at the target's flag (or still walking: then not ready).
    if (f.building >= buildings_.size() || !buildings_[f.building].used || buildings_[f.building].player == f.player) {
        sendSoldierHome(f);
        return;
    }
    Building& target = buildings_[f.building];
    const Flag* tf = network_.flag(target.flag);
    // Inside the building after the last defender: it is taken (the game
    // captures it when the winner walks in).
    if (f.task & kEnteringBuilding) {
        f.task = static_cast<u8>(f.task & ~kEnteringBuilding);
        if (f.pos == NodePos{target.pos[0], target.pos[1]}) {
            captureBuilding(f.building, f);
            return;
        }
    }
    // Short of the flag: the game's attackers wait on the node before it while
    // the flag is taken (someone fights there, a defender is out, another
    // soldier stands on it), and step on when it is free; a defender that won
    // and waits on it is to be fought. After 20 blocked steps it tries
    // another free node next to the flag.
    if (tf && !(f.pos == tf->pos)) {
        int toFlag = -1;
        for (int d = 0; d < kDirections; ++d)
            if (world_.neighbour(f.pos, static_cast<Dir>(d)) == tf->pos) toFlag = d;
        if (toFlag < 0) {
            if (auto p = offRoadPath(f.pos, tf->pos, 120)) {
                if (!p->empty()) p->pop_back();
                if (p->empty()) return;
                figures_.go(f, *p);
            } else {
                sendSoldierHome(f);
            }
            return;
        }
        if (flagTaken(f, *tf)) {
            if (++f.workTimer >= 20) {
                f.workTimer = 0;
                for (int d = 0; d < kDirections; ++d) {
                    const NodePos q = world_.neighbour(tf->pos, static_cast<Dir>(d));
                    if (q == f.pos || !nodePassable(world_, q) || (world_.object(q) & 0xC000) != 0) continue;
                    bool taken = false;
                    for (const Figure& o : figures_.all()) taken |= o.used && &o != &f && o.pos == q;
                    if (taken) continue;
                    if (auto p = offRoadPath(f.pos, q, 6)) {
                        figures_.go(f, *p);
                        return;
                    }
                }
            }
            return;
        }
        f.workTimer = 0;
        figures_.walk(f, static_cast<Dir>(toFlag));
        return;
    }
    // A defender that won stands on the flag: this attacker takes it on.
    for (std::size_t i = 0; i < figures_.all().size(); ++i) {
        Figure& o = figures_.at(static_cast<u16>(i));
        if (!o.used || o.state != FigureState::Defending || o.building != f.building || o.hunter != kNone || o.target != kWaitingAtFlag) continue;
        if (!tf || !(o.pos == tf->pos) || o.distance > 0) continue;
        o.target = -1;
        o.hunter = id;
        f.hunter = static_cast<u16>(i);
        f.state = FigureState::Fighting;
        f.workTimer = kFightRoundSteps;
        f.task = 0;
        return;
    }
    // Someone else is fighting here already: wait, back where it came from
    // rather than on the flag (the game: on its way, off the taken node).
    bool busy = false;
    for (const Figure& o : figures_.all())
        busy |= o.used && &o != &f && o.state == FigureState::Fighting && o.building == f.building && o.player == f.player;
    for (const Figure& o : figures_.all())
        busy |= o.used && o.state == FigureState::Defending && o.building == f.building && o.hunter == kNone && o.target != kWaitingAtFlag;
    if (busy) {
        if (tf && f.pos == tf->pos) {
            const int back = f.walkDir ? (static_cast<int>(*f.walkDir) + 3) % kDirections : 2;
            for (int d = 0; d < kDirections; ++d) {
                const Dir dir = static_cast<Dir>((back + d) % kDirections);  // the way it came first
                const NodePos q = world_.neighbour(f.pos, dir);
                if (!nodePassable(world_, q) || (world_.object(q) & 0xC000) != 0 || !landStepPossible(world_, f.pos, dir)) continue;
                bool taken = false;
                for (const Figure& o : figures_.all()) taken |= o.used && &o != &f && o.pos == q;
                if (taken) continue;
                figures_.walk(f, dir);
                break;
            }
        }
        return;
    }
    // A defender comes out: the weakest inside when the defence setting asks
    // for weak soldiers, else the strongest.
    int rank = -1;
    const bool hq = target.type == kBuildingHeadquarters;
    const bool weak = settings(target.player).military[kDefenseStrength] < 50;
    for (int k = 0; k < 5 && rank < 0; ++k) {
        int r = weak ? k : 4 - k;
        int n = hq ? target.stock.people[static_cast<std::size_t>(kFirstSoldierJob + r)] : target.soldiers[static_cast<std::size_t>(r)];
        if (n > 0) rank = r;
    }
    // None left in the stock: the headquarters' reserve, the lowest rank first.
    bool fromReserve = false;
    for (int r = 0; hq && rank < 0 && r < 5; ++r)
        if (target.reserveHeld[static_cast<std::size_t>(r)] > 0) rank = r, fromReserve = true;
    if (rank < 0) {
        if (target.defendersOut > 0) return;  // one of its defenders is still out
        // Nobody left: in through the door; taken when it is inside.
        f.task = static_cast<u8>(f.task | kEnteringBuilding);
        figures_.walk(f, Dir::NorthWest);
        return;
    }
    if (fromReserve) --target.reserveHeld[static_cast<std::size_t>(rank)];
    else if (hq) --target.stock.people[static_cast<std::size_t>(kFirstSoldierJob + rank)];
    else --target.soldiers[static_cast<std::size_t>(rank)];
    post(target, Notice::UnderAttack);  // the post keeps one letter per place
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
    a.task = 0;                          // round counter: 0 = getting ready, then odd = attacker strikes
}

// One round every few steps: the striker's blow against the other (the game's
// odds), a hit costs one hit point, the loser of the last point dies.
namespace {

// The game's fight animation table (imported): per nation, rank (0..4) and
// side (0, 1) seven record indices: blow, hit delay, block, two dodges, being
// hit, ready.
int fightAnim(int nation, int rank, int side, int k) {
    return exeTableU16(ExeTable::FightAnims, static_cast<std::size_t>(((nation * 5 + rank) * 2 + side) * 7 + k));
}
enum FightAnim { kBlow = 0, kHitDelay = 1, kBlock = 2, kDodge = 3, kHit = 5, kReady = 6 };
// The death animations (falling, with the cry, sound 54), by side.
constexpr int kDeathSide0 = 805, kDeathSide1 = 5566;

void startAnim(Figure& f, int record) {
    f.animating = true;
    f.animIndex = static_cast<u16>(record - 1);
}

}  // namespace

// One round: the striker's blow against the other (the game's odds); a hit
// costs one hit point, the loser of the last point falls. With the game's
// animations a round lasts until the first of the two animations ends (the
// first round is the two getting ready), otherwise a fixed time.
void Game::fightRound(u16 id, Figure& f) {
    if (f.hunter >= figures_.all().size() || !figures_.all()[f.hunter].used) {
        f.hunter = kNone;
        f.animating = false;
        if (f.species == 2) interceptorHome(f);
        else f.state = FigureState::Attacking;
        return;
    }
    Figure& d = figures_.at(f.hunter);
    const bool animated = animations_ != nullptr;
    // The defender first steps out to the flag (or walks up to meet the attacker).
    if (d.distance > 0 || !d.path.empty() || f.distance > 0 || !f.path.empty()) return;
    if (animated) {
        for (Figure* x : {&f, &d})
            if (x->animating) {
                AnimStep st = advanceAnimation(*animations_, x->animIndex, x->animBack);
                if (st.sound) soundEvents_.push_back({st.sound, x->pos});
                if (st.ended) x->animating = false;
            }
        // The first of the two animations to end starts the next round (the
        // other's is cut short), as in the game.
        if (f.animating && d.animating) return;
        f.animating = d.animating = false;
    } else if (--f.workTimer > 0) {
        return;
    } else {
        f.workTimer = kFightRoundSteps;
    }
    // Who fell in the round just over? The loser's building has one
    // soldier out less; the winner goes on: an attacker to its target, an
    // interceptor home, a defender back into its building.
    if (f.hp <= 0 || d.hp <= 0) {
        const bool attackerWon = d.hp <= 0;
        Figure& loser = attackerWon ? d : f;
        Figure& winner = attackerWon ? f : d;
        const bool loserOut = &loser == &f ? f.species == 2 : !(d.task & kFieldAttacker);
        if (loserOut && loser.building < buildings_.size() && buildings_[loser.building].defendersOut > 0) --buildings_[loser.building].defendersOut;
        ++stats_[static_cast<std::size_t>(winner.player & 7)].kills;
        // The loser falls: the game's death animation (record 805 for side
        // 0, 5566 for side 1), then it is gone.
        const bool loserSide0 = &loser == &f;
        loser.state = FigureState::Dying;
        loser.hunter = kNone;
        loser.path.clear();
        loser.animating = false;
        loser.workTimer = kFightRoundSteps;
        if (animated) startAnim(loser, loserSide0 ? kDeathSide0 : kDeathSide1);
        winner.hunter = kNone;
        winner.animating = false;
        const bool winnerAttacks = &winner == &f ? f.species != 2 : (d.task & kFieldAttacker) != 0;
        if (winnerAttacks) {
            winner.state = FigureState::Attacking;  // on to the target (or the next defender at its flag)
            winner.task = 0;
        } else if (winner.species == 2) {
            interceptorHome(winner);
        } else {
            winner.state = FigureState::Defending;
            if (attackerNear(winner)) winner.target = kWaitingAtFlag;  // the next one comes to it
            else figures_.walk(winner, Dir::NorthWest);
        }
        (void)id;
        return;
    }
    const int nf = nations_[static_cast<std::size_t>(f.player % 8)] & 3, nd = nations_[static_cast<std::size_t>(d.player % 8)] & 3;
    const int rf = rankOf(f), rd = rankOf(d);
    // Side 0 is the attacker, side 1 the defender.
    if (f.task == 0) {
        ++f.task;
        if (animated) startAnim(f, fightAnim(nf, rf, 0, kReady)), startAnim(d, fightAnim(nd, rd, 1, kReady));
        return;
    }
    const bool attackerStrikes = (f.task & 1) != 0;
    ++f.task;
    Figure& striker = attackerStrikes ? f : d;
    Figure& other = attackerStrikes ? d : f;
    const int ns = attackerStrikes ? nf : nd, no = attackerStrikes ? nd : nf;
    const int rs = attackerStrikes ? rf : rd, ro = attackerStrikes ? rd : rf;
    const int ss = attackerStrikes ? 0 : 1, so = 1 - ss;
    const int attackValue = (static_cast<int>(striker.job) - 21) * 10 + 60;
    const int defendValue = (static_cast<int>(other.job) - 21) * 10 + 60;
    int reaction;
    if (attackValue <= static_cast<int>(rng_.below(131))) {
        reaction = kDodge + static_cast<int>(rng_.below(2));  // missed: a dodge
    } else if (defendValue > static_cast<int>(rng_.below(161))) {
        reaction = kBlock;
    } else {
        reaction = kHit;
        --other.hp;
    }
    if (animated) {
        startAnim(striker, fightAnim(ns, rs, ss, kBlow));
        int start = fightAnim(no, ro, so, reaction);
        if (reaction == kHit) start += fightAnim(no, rs, ss, kHitDelay);  // the hit lands with the blow
        startAnim(other, start);
    }
}

void Game::destroyBuilding(u16 id) {
    Building& b = buildings_[id];
    if (!b.used) return;
    NodePos p{b.pos[0], b.pos[1]};
    // Everyone inside comes out lost, as in the game: the worker, a military
    // building's soldiers, a storehouse's people; a site's builder at work.
    const BuildingTypeInfo& info = buildingType(b.type);
    auto lostOne = [&](int job) { lostSpawns_.push_back({b.player, job, p}); };
    if (b.finished) {
        if (info.category() == 1 && b.workerHome && info.workerJob() != 0xFF) lostOne(info.workerJob());
        if (isStorehouse(b))
            for (int j = 0; j < kJobTypes; ++j)
                for (int n = 0; n < b.stock.people[static_cast<std::size_t>(j)]; ++n) lostOne(j);
        if (info.military())
            for (std::size_t r = 0; r < b.soldiers.size(); ++r)
                for (int n = 0; n < b.soldiers[r]; ++n) lostOne(kFirstSoldierJob + static_cast<int>(r));
    } else if (b.builder < figures_.all().size() && figures_.all()[b.builder].used && b.builderPresent) {
        becomeLost(figures_.at(b.builder));
        b.builder = kNone;
    }
    // It burns: fire for 5 sweeps (small for huts and mines, big otherwise),
    // then ashes for 2, then nothing.
    int size = buildingType(b.type).size();
    u16 fire = static_cast<u16>(0xDC05 | ((size == 2 || size == 4) ? 1 : 0) << 8);
    if ((world_.object(p) & 0xC000) == kObjectBuilding) world_.setObject(p, fire);
    // Its step of road to the flag goes with it (the flag keeps its own roads).
    const int shift = road_bits::shiftFor(Dir::SouthEast);
    world_.setRoads(p, static_cast<u8>(world_.roads(p) & ~(3 << shift) & ~(3 << road_bits::kNodeShift)));
    b.used = false;
    updateBuildQualityNeighbourhood(world_, p);
}

// No defender left: the attacker walks in. A military building changes hands
// (its roads go); a headquarters is destroyed. Then land is recomputed and
// whatever lies on land a player lost is removed.
void Game::captureBuilding(u16 id, Figure& winner) {
    Building& b = buildings_[id];
    post(b, Notice::BuildingLost);
    const int loser = b.player;
    if (b.type == kBuildingHeadquarters) {
        destroyBuilding(id);
        sendSoldierHome(winner);
    } else {
        b.player = winner.player;
        for (WareRequest& r : requests_)
            if (r.used && r.person() && r.building == id) r.used = false;  // its old owner's soldiers
        b.recordOwner = static_cast<u8>(winner.player);  // its military record (and flag) change owner too
        b.soldiers = {};
        b.soldiers[static_cast<std::size_t>(rankOf(winner))] = 1;
        b.soldiersComing = 0;
        b.defendersOut = 0;
        b.occupied = true;
        network_.takeOverFlag(b.flag, winner.player);
        // Flags on the seven nodes around the building's footprint (SW, W,
        // W+NW, 2·NW, NW, NW+NE, NE) go, with their roads and wares.
        static constexpr Dir kAround[7] = {Dir::SouthWest, Dir::NorthWest, Dir::NorthWest, Dir::NorthEast,
                                           Dir::SouthEast, Dir::NorthEast, Dir::SouthEast};
        NodePos q{b.pos[0], b.pos[1]};
        for (Dir d : kAround) {
            q = world_.neighbour(q, d);
            if (auto fl = network_.flagAt(q); fl && *fl != b.flag) {
                for (Ware& w : wares_)
                    if (w.used && w.flag == *fl) w = Ware{};
                loseWalkersAtFlag(*fl);
                network_.removeFlag(*fl);
            }
        }
        post(b, Notice::BuildingTaken);
        const int newOwner = winner.player;
        winner = Figure{};
        // The new owner's other attackers of it nearer than 6 go in while
        // there is room; the others go home.
        const int room = buildingType(b.type).soldierCapacity();
        for (std::size_t i = 0; i < figures_.all().size(); ++i) {
            Figure& o = figures_.at(static_cast<u16>(i));
            if (!o.used || o.player != newOwner || o.building != id || (o.state != FigureState::Attacking)) continue;
            int inside = 0;
            for (int n : b.soldiers) inside += n;
            if (inside < room && world_.distance(o.pos, {b.pos[0], b.pos[1]}) < 6) {
                ++b.soldiers[static_cast<std::size_t>(rankOf(o))];
                o = Figure{};
            } else {
                sendSoldierHome(o);
            }
        }
    }
    // The other neighbours that lose land get a letter (the loser has one).
    if (b.used) updateTerritory(&b, loser);
    else updateTerritory();
    resolveLandLoss();
}

// What stands on land its player no longer owns, or on the territory's edge,
// goes (the game's rule after a territory change): buildings burn, roads
// crossing such land and flags on it are removed, with the wares there.
void Game::resolveLandLoss() {
    auto lostTo = [&](int player, NodePos p) { return world_.owner(p) != player || world_.borderNode(p); };
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        const Building& b = buildings_[i];
        if (b.used && lostTo(b.player, {b.pos[0], b.pos[1]})) destroyBuilding(static_cast<u16>(i));
    }
    for (std::size_t i = 0; i < network_.roadCount(); ++i) {
        const Road* r = network_.road(static_cast<u16>(i));
        const Flag* start = r ? network_.flag(r->startFlag) : nullptr;
        if (!start) continue;
        const bool lost = std::any_of(r->nodes.begin(), r->nodes.end(), [&](NodePos n) { return lostTo(start->player, n); });
        if (!lost) continue;
        loseWalkersOn(static_cast<u16>(i));
        network_.removeRoad(static_cast<u16>(i));
        for (Ware& w : wares_)
            if (w.used && w.flag != kNone && w.nextRoad == i) w.nextRoad = kNone, w.carrier = kNone;
    }
    for (std::size_t i = 0; i < network_.flagCount(); ++i) {
        const Flag* fl = network_.flag(static_cast<u16>(i));
        if (!fl || !lostTo(fl->player, fl->pos)) continue;
        for (Ware& w : wares_)
            if (w.used && w.flag == i) w = Ware{};
        loseWalkersAtFlag(static_cast<u16>(i));
        network_.removeFlag(static_cast<u16>(i));
    }
    updateBuildQualityAll(world_);
}

}  // namespace s2
