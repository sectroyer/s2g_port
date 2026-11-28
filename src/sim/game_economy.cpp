// SPDX-License-Identifier: GPL-3.0-or-later
// Wares, carriers and construction. See docs/rules/economy.md.
#include "sim/game.h"
#include <cstdlib>

#include "core/exe_tables.h"

#include "sim/build_quality.h"

#include <algorithm>

namespace s2 {

namespace {

enum CarrierTask : u8 { kIdle = 0, kFetch = 1, kCarry = 2, kDeliver = 3, kReturn = 4 };

// Node `i` of a road: 0 = start flag, 1..n = road nodes, n + 1 = end flag.
NodePos roadNode(const RoadNetwork& net, const Road& r, int i) {
    if (i <= 0) return net.flag(r.startFlag)->pos;
    if (i > static_cast<int>(r.nodes.size())) return net.flag(r.endFlag)->pos;
    return r.nodes[static_cast<std::size_t>(i - 1)];
}

int roadEnd(const Road& r) { return static_cast<int>(r.nodes.size()) + 1; }

std::optional<Dir> dirTo(const World& w, NodePos a, NodePos b) {
    for (int d = 0; d < kDirections; ++d)
        if (w.neighbour(a, static_cast<Dir>(d)) == b) return static_cast<Dir>(d);
    return std::nullopt;
}

int materialIndex(int wareType) { return wareType == kWareBoards ? 0 : wareType == kWareStones ? 1 : -1; }

}  // namespace

int Game::freeSlot(const Flag& f) const {
    for (int i = 0; i < kFlagWareSlots; ++i)
        if (f.wares[static_cast<std::size_t>(i)] == kNone) return i;
    return -1;
}

bool Game::isStorehouse(const Building& b) const {
    return b.used && b.finished && buildingType(b.type).category() == 2;
}

u16 Game::nearestStorehouse(int player, u16 nearFlag, const std::function<bool(const Building&)>& accept, int maxCost) const {
    u16 best = kNone;
    int bestCost = 1 << 30;
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        const Building& b = buildings_[i];
        if (!isStorehouse(b) || b.player != player || (accept && !accept(b))) continue;
        auto cost = network_.routeCost(b.flag, nearFlag);
        if (!cost || *cost >= bestCost || *cost > maxCost) continue;
        bestCost = *cost;
        best = static_cast<u16>(i);
    }
    return best;
}

u16 Game::homeFor(int player, u16 nearFlag, int job, int maxCost) const {
    const auto j = static_cast<std::size_t>(job) % kJobTypes;
    u16 st = nearestStorehouse(player, nearFlag, [&](const Building& b) { return !(b.storePeople[j] & Building::kStoreNot); }, maxCost);
    return st != kNone ? st : nearestStorehouse(player, nearFlag, {}, maxCost);
}

void Game::sendHome(Figure& f, u16 fromFlag) {
    const Flag* from = network_.flag(fromFlag);
    const u16 storeId = from ? homeFor(f.player, fromFlag, static_cast<int>(f.job), 250) : kNone;
    auto path = storeId != kNone ? figures_.pathBetweenFlags(from->pos, network_.flag(buildings_[storeId].flag)->pos) : std::nullopt;
    if (!path) return becomeLost(f);
    path->push_back(Dir::NorthWest);
    f.state = FigureState::GoingToStore;
    f.task = 1;  // by road
    f.building = storeId;
    figures_.go(f, *path);
}

void Game::loseWalkersOn(u16 roadId) {
    const Road* r = network_.road(roadId);
    if (!r) return;
    for (std::size_t i = 0; i < figures_.all().size(); ++i) {
        Figure& f = figures_.at(static_cast<u16>(i));
        if (!f.used || f.job == FigureJob::Animal) continue;
        const bool byRoad = f.state == FigureState::GoingToWork || f.state == FigureState::GoingToSite || f.state == FigureState::GoingHome ||
                            f.state == FigureState::GoingToRoad || (f.state == FigureState::GoingToStore && f.task == 1);
        if (byRoad && std::find(r->nodes.begin(), r->nodes.end(), f.pos) != r->nodes.end()) becomeLost(f);
    }
}

void Game::loseWalkersAtFlag(u16 flagId) {
    if (const Flag* fl = network_.flag(flagId))
        for (u16 r : fl->road)
            if (r != kNone) loseWalkersOn(r);
}

// The game's lost settler: what he carries is lost, and he has 30..129 steps
// (a soldier 254) to find a storehouse.
void Game::becomeLost(Figure& f) {
    if (f.ware != kNone && f.ware < wares_.size()) wares_[f.ware] = Ware{};
    f.ware = kNone;
    f.carryItem = 0xFF;
    f.building = kNone;
    f.road = kNone;
    const int job = static_cast<int>(f.job);
    f.workTimer = job >= 22 && job <= 26 ? 254 : 30 + static_cast<int>(rng_.below(100));
    f.state = FigureState::Lost;
    f.path.clear();
    f.face = static_cast<u8>(f.walkDir ? static_cast<int>(*f.walkDir) : 0);  // his heading
}

// Each step: one lost settler a step looks for the nearest storehouse of his
// (straight line) that takes his job, and walks there off-road if he can
// (60 steps at most); the others wander, keeping roughly their heading. When
// his time is up, or he cannot step anywhere, he dies and leaves remains.
void Game::lostStep(Figure& f) {
    auto die = [&] {
        if (world_.object(f.pos) == 0) {
            world_.setObject(f.pos, 0xD7AF);  // his remains
            updateBuildQualityNeighbourhood(world_, f.pos);
        }
        f = Figure{};
    };
    if (--f.workTimer <= 0) return die();
    if (lostSearchTick_ != tick_) {
        lostSearchTick_ = tick_;
        const auto j = static_cast<std::size_t>(f.job) % kJobTypes;
        u16 best = kNone;
        int bestDist = 1 << 30;
        for (std::size_t i = 0; i < buildings_.size(); ++i) {
            const Building& b = buildings_[i];
            if (!isStorehouse(b) || b.player != f.player || (b.storePeople[j] & Building::kStoreNot)) continue;
            const Flag* fl = network_.flag(b.flag);
            if (!fl) continue;
            const int d = world_.distance(f.pos, fl->pos);
            if (d < bestDist) bestDist = d, best = static_cast<u16>(i);
        }
        if (best != kNone)
            if (auto path = offRoadPath(f.pos, network_.flag(buildings_[best].flag)->pos, 60)) {
                path->push_back(Dir::NorthWest);
                f.state = FigureState::GoingToStore;
                f.task = 0;  // off-road
                f.building = best;
                figures_.go(f, *path);
                return;
            }
    }
    const int heading = f.face % kDirections;  // (the step's direction is cleared on arrival)
    std::vector<Dir> pick;
    for (int d = 0; d < kDirections; ++d) {
        const NodePos q = world_.neighbour(f.pos, static_cast<Dir>(d));
        if (!nodePassable(world_, q) || fightAt(q)) continue;
        pick.push_back(static_cast<Dir>(d));
        if (d == (heading + 5) % 6 || d == (heading + 1) % 6)
            for (int k = 0; k < 6; ++k) pick.push_back(static_cast<Dir>(d));
    }
    if (pick.empty()) return die();
    const Dir d = pick[rng_.below(static_cast<std::uint32_t>(pick.size()))];
    f.face = static_cast<u8>(d);
    figures_.walk(f, d);
}

// The game's take-out (every other 48-step round of a storehouse with its
// flag not full): a ware set to go out, the first in transport order the
// storehouse has, is put at its flag without a destination (the destination
// round finds another storehouse for it); in the rounds between, a settler
// set to go out walks to the cheapest other storehouse that takes it.
void Game::takeOut(u16 id) {
    Building& b = buildings_[id];
    b.takeOutTurn = !b.takeOutTurn;
    const Flag* f = network_.flag(b.flag);
    if (!f || freeSlot(*f) < 0) return;
    if (b.takeOutTurn) {
        const PlayerSettings& st = settings(b.player);
        for (int rank = 0; rank < kTransportGroups; ++rank)
            for (int w = 0; w < kWareTypes; ++w) {
                const auto k = static_cast<std::size_t>(w);
                if (wareGroup(w) != st.transportGroupAt(rank)) continue;
                if (!(b.storeWares[k] & Building::kStoreOut) || b.stock.wares[k] <= 0) continue;
                if (newWare(b.player, w, b.flag, kNone)) --b.stock.wares[k];
                return;
            }
        return;
    }
    for (int j = 0; j < kJobTypes; ++j) {
        const auto k = static_cast<std::size_t>(j);
        if (!(b.storePeople[k] & Building::kStoreOut) || b.stock.people[k] <= 0) continue;
        u16 to = nearestStorehouse(b.player, b.flag, [&](const Building& o) { return &o != &b && !(o.storePeople[k] & (Building::kStoreNot | Building::kStoreOut)); });
        if (to == kNone) return;
        auto path = figures_.pathBetweenFlags(f->pos, network_.flag(buildings_[to].flag)->pos);
        if (!path) return;
        path->insert(path->begin(), Dir::SouthEast);
        path->push_back(Dir::NorthWest);
        --b.stock.people[k];
        u16 fig = figures_.spawn(b.player, static_cast<FigureJob>(j), FigureState::GoingToWork, {b.pos[0], b.pos[1]}, *path);
        figures_.at(fig).building = to;
        return;
    }
}

// Any storehouse of the player (for figures that are not at a flag).
u16 Game::storehouseIndexOf(int player) const {
    for (std::size_t i = 0; i < buildings_.size(); ++i)
        if (isStorehouse(buildings_[i]) && buildings_[i].player == player) return static_cast<u16>(i);
    return kNone;
}

Building* Game::storehouseOf(int player) {
    u16 i = storehouseIndexOf(player);
    return i == kNone ? nullptr : &buildings_[i];
}

std::optional<u16> Game::newWare(int player, int type, u16 flagId, u16 destination) {
    Flag* f = network_.mutableFlag(flagId);
    if (!f) return std::nullopt;
    int slot = freeSlot(*f);
    if (slot < 0) return std::nullopt;
    std::optional<u16> route = kNone;  // no destination yet: it waits for one
    if (destination != kNone) route = network_.nextRoadToward(flagId, buildings_[destination].flag);
    if (!route) return std::nullopt;
    Ware w;
    w.used = true;
    w.type = static_cast<u8>(type);
    w.player = player;
    w.flag = flagId;
    w.destination = destination;
    w.nextRoad = *route;
    u16 id = static_cast<u16>(wares_.size());
    for (std::size_t i = 0; i < wares_.size(); ++i)
        if (!wares_[i].used) {
            id = static_cast<u16>(i);
            break;
        }
    if (id == wares_.size()) wares_.push_back(w);
    else wares_[id] = w;
    f->wares[static_cast<std::size_t>(slot)] = id;
    return id;
}

// Job requests (every 16 steps in the game): construction sites without a
// builder get one from the storehouse; the moment a builder is assigned,
// all of the site's materials are requested at once (they then come through
// the 80-step request queue). Also workers, donkeys, and wares that lost
// their way look for a new one.
void Game::applyRoadSplits() {
    for (const RoadNetwork::Split& s : network_.takeSplits()) {
        const int cut = static_cast<int>(s.at) + 1;  // the new flag's index along the old road
        for (std::size_t i = 0; i < figures_.all().size(); ++i) {
            Figure& f = figures_.at(static_cast<u16>(i));
            if (!f.used || f.road != s.road || (f.job != FigureJob::Carrier && f.job != FigureJob::Donkey)) continue;
            if (f.state != FigureState::OnRoad) {
                // Still walking to the road: it serves the part with its target.
                if (f.roadIndex > cut) f.road = s.second, f.roadIndex -= cut;
                else f.roadIndex = std::min(f.roadIndex, cut);
                continue;
            }
            if (f.roadIndex > cut || (f.roadIndex == cut && f.target > cut)) {
                f.road = s.second;
                f.roadIndex -= cut;
                f.target = std::max(0, f.target - cut);
            } else {
                f.target = std::min(f.target, cut);
            }
        }
        // Wares waiting at the old end for the old road now take the second one.
        const Road* second = network_.road(s.second);
        if (!second) continue;
        for (Ware& w : wares_)
            if (w.used && w.flag == second->endFlag && w.nextRoad == s.road) w.nextRoad = s.second;
        // Wares carried towards the cut find their way again at the new flag.
        for (Ware& w : wares_)
            if (w.used && w.flag == kNone && w.nextRoad == s.road) w.nextRoad = kNone;
        // A ware waiting for a carrier that now serves the other part is free again.
        for (Ware& w : wares_) {
            if (!w.used || w.flag == kNone || w.carrier == kNone || w.carrier >= figures_.all().size()) continue;
            Figure& c = figures_.at(w.carrier);
            const Road* r = network_.road(c.road);
            if (c.used && r && (r->startFlag == w.flag || r->endFlag == w.flag)) continue;
            if (c.used && c.task == kFetch) c.task = kIdle;
            w.carrier = kNone;
        }
    }
}

// A builder for a site: from the nearest storehouse with one (or a helper
// and a hammer); the site's materials are asked for with him.
bool Game::serveBuilder(const WareRequest& r) {
    Building& site = buildings_[r.building];
    if (!site.used || site.finished || site.builder != kNone) return true;  // nothing (more) to do
    const std::size_t si = r.building;
    u16 storeId = nearestStorehouse(site.player, site.flag, [](const Building& st) {
        return st.stock.people[kJobBuilder] > 0 || (st.stock.people[kJobHelper] > 0 && st.stock.wares[20] > 0);
    }, kRequestReach);
    if (storeId == kNone) {
        notePersonOverseas(site.player, site.flag, kJobBuilder);
        return false;
    }
    Building* store = &buildings_[storeId];
    const Flag* storeFlag = network_.flag(store->flag);
    if (!storeFlag) return false;
    auto path = figures_.pathBetweenFlags(storeFlag->pos, network_.flag(site.flag)->pos);
    if (!path) return false;
    Inventory& stock = store->stock;
    if (stock.people[kJobBuilder] <= 0) --stock.people[kJobHelper], --stock.wares[20], ++stock.people[kJobBuilder];  // a helper with a hammer
    path->push_back(Dir::NorthWest);  // into the site
    site.builder = figures_.spawn(site.player, FigureJob::Builder, FigureState::GoingToSite, storeFlag->pos, *path);
    figures_.at(site.builder).building = static_cast<u16>(si);
    --stock.people[kJobBuilder];
    const BuildingTypeInfo& info = buildingType(site.type);
    for (int k = 0; k < 2; ++k)
        for (int n = site.ordered[static_cast<std::size_t>(k)]; n < info.material(k); ++n) {  // what is not ordered yet
            addRequest(static_cast<u16>(si), k == 0 ? kWareBoards : kWareStones);
            ++site.ordered[static_cast<std::size_t>(k)];
        }
    return true;
}

void Game::addRoadRequest(u16 road, int job) {
    WareRequest q{kNone, 0, 70};
    q.job = static_cast<u8>(job);
    q.road = road;
    putRequest(q);
}

bool Game::serveRoad(const WareRequest& q) {
    Road* r = network_.mutableRoad(q.road);
    if (!r) return true;  // the road is gone
    const Flag* start = network_.flag(r->startFlag);
    if (!start) return true;
    if (q.job == 29) {
        if (r->type != RoadType::Donkey || r->donkey != kNone || r->donkeyOnTheWay) return true;
        u16 storeId = nearestStorehouse(start->player, r->startFlag, [](const Building& st) { return st.stock.people[29] > 0; }, kRequestReach);
        if (storeId == kNone) return false;
        Building* store = &buildings_[storeId];
        const Flag* storeFlag = network_.flag(store->flag);
        auto id = storeFlag ? figures_.sendCarrier(start->player, storeFlag->pos, q.road, FigureJob::Donkey) : std::nullopt;
        if (!id) return false;
        --store->stock.people[29];
        r->donkey = *id;
        return true;
    }
    for (const Figure& f : figures_.all())
        if (f.used && f.job == FigureJob::Carrier && f.road == q.road) return true;  // it has one
    if (sendRoadCarrier(q.road)) return true;
    notePersonOverseas(start->player, r->startFlag, kJobHelper);
    return false;
}

bool Game::sendRoadCarrier(u16 roadId) {
    const Road* r = network_.road(roadId);
    if (!r) return false;
    const Flag* start = network_.flag(r->startFlag);
    if (!start) return false;
    const bool sea = r->type == RoadType::Sea;
    constexpr std::size_t kBoat = 30;
    u16 storeId = nearestStorehouse(start->player, r->startFlag, [&](const Building& st) {
        return st.stock.people[kJobHelper] > 0 && (!sea || st.stock.wares[kBoat] > 0);
    }, kRequestReach);
    if (storeId == kNone) return false;
    Building& b = buildings_[storeId];
    const Flag* storeFlag = network_.flag(b.flag);
    if (!storeFlag || !figures_.sendCarrier(start->player, storeFlag->pos, roadId)) return false;
    --b.stock.people[kJobHelper];
    if (sea) --b.stock.wares[kBoat];
    return true;
}

// People sent for by harbours: for an expedition (its builder), or for
// another island (overseas). One is walked into the harbour from the
// cheapest storehouse that has one (or a helper and the job's tool); an
// overseas request nobody can serve moves on to the next harbour.
void Game::servePersonRequests() {
    std::vector<PersonRequest> keep;
    for (PersonRequest r : personRequests_) {
        if (r.building >= buildings_.size()) continue;
        Building& b = buildings_[r.building];
        if (!b.used || b.harbour >= harbours_.size()) continue;
        const bool own = r.origin != kNone;
        const auto job = static_cast<std::size_t>(r.job);
        if (own && b.harbour != r.origin && b.stock.people[job] > 0) continue;  // there: ships take it
        if (!own && (!harbours_[b.harbour].expedition || harbours_[b.harbour].builder)) continue;
        const bool soldier = r.job >= kJobPrivate && r.job <= kJobGeneral;
        const int tool = soldier ? 0xFF : jobFigure(0, r.job).tool;
        auto canMake = [&](const Inventory& st) {
            return !soldier && st.people[kJobHelper] > 0 && (tool == 0xFF || (tool < kWareTypes && st.wares[static_cast<std::size_t>(tool)] > 0));
        };
        u16 storeId = nearestStorehouse(b.player, b.flag, [&](const Building& st) { return &st != &b && (st.stock.people[job] > 0 || canMake(st.stock)); });
        const Flag* from = storeId == kNone ? nullptr : network_.flag(buildings_[storeId].flag);
        const Flag* to = network_.flag(b.flag);
        auto path = from && to ? figures_.pathBetweenFlags(from->pos, to->pos) : std::nullopt;
        if (!path) {
            if (own) r.building = nextHarbour(b.harbour);
            keep.push_back(r);
            continue;
        }
        Inventory& st = buildings_[storeId].stock;
        if (st.people[job] <= 0) {
            if (tool != 0xFF) --st.wares[static_cast<std::size_t>(tool)];
            --st.people[kJobHelper];
            ++st.people[job];
        }
        --st.people[job];
        path->push_back(Dir::NorthWest);
        u16 id = figures_.spawn(b.player, static_cast<FigureJob>(r.job), FigureState::GoingToWork, from->pos, *path);
        figures_.at(id).building = r.building;
    }
    personRequests_ = std::move(keep);
}

void Game::dispatch() {
    // Harbours: new ones get their record; the people their islands wait for
    // are counted afresh below.
    if (!harbours_.empty() || std::any_of(buildings_.begin(), buildings_.end(), [](const Building& b) { return b.used && b.type == 23 && b.finished; })) {
        updateHarbours();
        for (Harbour& h : harbours_) h.demandP.fill(0);
    }
    // Roads still without a carrier, and donkey roads without a donkey, ask
    // for one (a request in the shared table, priority 70).
    {
        std::vector<bool> served(network_.roadCount(), false), asked(network_.roadCount(), false), askedDonkey(network_.roadCount(), false);
        for (const Figure& f : figures_.all())
            if (f.used && f.job == FigureJob::Carrier && f.road < served.size()) served[f.road] = true;
        for (const WareRequest& q : requests_)
            if (q.used && q.road < asked.size()) (q.job == 29 ? askedDonkey : asked)[q.road] = true;
        for (std::size_t i = 0; i < served.size(); ++i) {
            const Road* r = network_.road(static_cast<u16>(i));
            if (!r) continue;
            if (!served[i] && !asked[i]) addRoadRequest(static_cast<u16>(i), kJobHelper);
            if (r->type == RoadType::Donkey && r->donkey == kNone && !r->donkeyOnTheWay && !askedDonkey[i]) addRoadRequest(static_cast<u16>(i), 29);
        }
    }
    // Sites without a builder ask for one in the request table (priority 50,
    // once), as the game does; the request round sends him from the nearest
    // storehouse with one (or a helper and a hammer).
    {
        std::vector<bool> asked(buildings_.size(), false);
        for (const WareRequest& r : requests_)
            if (r.used && r.person() && r.job == kJobBuilder && r.building < asked.size()) asked[r.building] = true;
        for (std::size_t si = 0; si < buildings_.size(); ++si) {
            const Building& site = buildings_[si];
            if (site.used && !site.finished && site.builder == kNone && !site.builderPresent && !asked[si]) addPersonRequest(static_cast<u16>(si), kJobBuilder, 50);
        }
    }
    requestWorkers();
    requestSoldiers();
    if (!harbours_.empty()) {
        servePersonRequests();
        fillExpeditions();
    }
    // A ware whose building is gone looks for a new destination (the next
    // destination round).
    for (Ware& w : wares_)
        if (w.used && w.flag != kNone && w.destination != kNone && !buildings_[w.destination].used) w.destination = kNone, w.nextRoad = kNone;
    for (Ware& w : wares_)
        if (w.used && w.flag != kNone && w.destination != kNone && w.nextRoad == kNone && w.carrier == kNone) {
            auto r = network_.nextRoadToward(w.flag, buildings_[w.destination].flag);
            if (r && *r != kNone) w.nextRoad = *r;
        }
}

void Game::figureReady(u16 id) {
    Figure& f = figures_.at(id);
    if (f.state == FigureState::Lost) return lostStep(f);
    if (f.state == FigureState::GoingToStore) {
        // Into the storehouse's stock.
        if (f.building < buildings_.size() && buildings_[f.building].used && isStorehouse(buildings_[f.building]) &&
            buildings_[f.building].player == f.player)
            ++buildings_[f.building].stock.people[static_cast<std::size_t>(f.job) % kJobTypes];
        f = Figure{};
        return;
    }
    if (f.job == static_cast<FigureJob>(21)) return geologistReady(id, f);
    if (f.job == static_cast<FigureJob>(27) && f.building == kNone && f.target >= 0) return scoutReady(f);  // a scout, not a lookout tower's
    switch (f.state) {
        case FigureState::GoingToWork:
        case FigureState::GoingOut:
        case FigureState::Working:
        case FigureState::Returning: workerReady(id, f); return;  // building workers (any job, helpers too)
        case FigureState::CarryingOut: carrierOutReady(f); return;
        case FigureState::Attacking:
        case FigureState::Fighting:
        case FigureState::Defending:
        case FigureState::Dying:
        case FigureState::SoldierHome: soldierReady(id, f); return;
        default: break;
    }
    switch (f.job) {
        case FigureJob::Animal: animalReady(id, f); break;
        case FigureJob::Carrier:
        case FigureJob::Donkey: carrierReady(id, f); break;
        case FigureJob::Builder: builderReady(id, f); break;
        default: workerReady(id, f); break;
    }
}

void Game::deliver(u16 wareId) {
    Ware& w = wares_[wareId];
    Building& b = buildings_[w.destination];
    int k = materialIndex(w.type);
    if (!b.finished && k >= 0) {
        ++b.delivered[static_cast<std::size_t>(k)];
    } else if (!isStorehouse(b)) {
        const BuildingTypeInfo& info = buildingType(b.type);
        for (std::size_t i = 0; i < 4; ++i)
            if (info.input(static_cast<int>(i)) == w.type) {
                ++b.inputs[i];
                if (b.inputsOrdered[i] > 0) --b.inputsOrdered[i];
                break;
            }
    } else {
        ++b.stock.wares[w.type];
    }
    w = Ware{};
}

void Game::carrierStepToward(Figure& f, const Road& r) {
    if (f.roadIndex == f.target) return;
    int next = f.roadIndex + (f.target > f.roadIndex ? 1 : -1);
    // A fight on the node ahead: the carrier waits; standing on one, it steps
    // back the way it came (the game's road figures make room for fights).
    const NodePos here = roadNode(network_, r, f.roadIndex), ahead = roadNode(network_, r, next);
    if (fightAt(ahead)) return;
    if (fightAt(here)) {
        const int back = f.roadIndex + (f.target > f.roadIndex ? -1 : 1);
        if (back >= 0 && back <= static_cast<int>(r.nodes.size()) + 1)
            if (auto d = dirTo(world_, here, roadNode(network_, r, back))) {
                f.roadIndex = back;
                figures_.walk(f, *d);
            }
        return;
    }
    auto d = dirTo(world_, here, ahead);
    if (!d) return;
    f.roadIndex = next;
    figures_.walk(f, *d);
}

// Whether two soldiers are fighting on node `p` (both standing there).
bool Game::fightAt(NodePos p) const {
    for (const Figure& o : figures_.all())
        if (o.used && o.state == FigureState::Fighting && o.pos == p && o.distance == 0 && o.path.empty() && o.hunter < figures_.all().size()) {
            const Figure& d = figures_.all()[o.hunter];
            if (d.used && d.pos == p && d.distance == 0) return true;
        }
    return false;
}

// Looks for a ware at road end `end` (0 or n + 1) that leaves by this road;
// of several, the one first in the player's transport order.
bool Game::carrierTakeWaiting(u16 id, Figure& f, const Road& r, int end) {
    u16 flagId = end == 0 ? r.startFlag : r.endFlag;
    const Flag* fl = network_.flag(flagId);
    const PlayerSettings& st = settings(fl->player);
    Ware* best = nullptr;
    int bestRank = kTransportGroups;
    for (u16 wid : fl->wares) {
        if (wid == kNone) continue;
        Ware& w = wares_[wid];
        if (w.nextRoad != f.road || w.carrier != kNone) continue;
        int rank = st.transport[static_cast<std::size_t>(wareGroup(w.type))];
        if (rank < bestRank) best = &w, bestRank = rank;
    }
    if (!best) return false;
    best->carrier = id;
    f.task = kFetch;
    f.target = end;
    return true;
}

int Game::returnWareSlot(const Flag& fl, u16 road) const {
    const PlayerSettings& st = settings(fl.player);
    int best = -1, bestRank = kTransportGroups;
    for (std::size_t k = 0; k < fl.wares.size(); ++k) {
        const u16 wid = fl.wares[k];
        if (wid == kNone || wares_[wid].nextRoad != road) continue;
        const int rank = st.transport[static_cast<std::size_t>(wareGroup(wares_[wid].type))];
        if (rank < bestRank) best = static_cast<int>(k), bestRank = rank;
    }
    return best;
}

void Game::carrierAfterDrop(u16 id, Figure& f, const Road& r) {
    // Take a ware going back along the road right away, else back to the middle.
    f.task = kIdle;
    f.target = (static_cast<int>(r.nodes.size()) + 1) / 2;
    if (carrierTakeWaiting(id, f, r, f.roadIndex)) {
        carrierReady(id, f);  // picks it up now
        return;
    }
    carrierStepToward(f, r);
}

void Game::carrierReady(u16 id, Figure& f) {
    const Road* r = network_.road(f.road);
    if (!r) {
        // Its road is gone: as in the game, it is lost (and finds a
        // storehouse off-road, or dies).
        becomeLost(f);
        return;
    }
    const int last = roadEnd(*r);
    if (f.state == FigureState::GoingToRoad) {
        f.state = FigureState::OnRoad;
        if (Road* mr = network_.mutableRoad(f.road)) mr->carrierArrived = true;
        f.roadIndex = 0;
        for (int i = 0; i <= last; ++i)
            if (roadNode(network_, *r, i) == f.pos) f.roadIndex = i;
        f.task = kIdle;
        f.target = (static_cast<int>(r->nodes.size()) + 1) / 2;
    }
    if (f.state != FigureState::OnRoad) return;

    switch (f.task) {
        case kIdle:
            if (f.roadIndex != f.target) return carrierStepToward(f, *r);
            // Looks for work every third step (staggered by figure).
            if ((tick_ + id) % 3 != 0) return;
            if (carrierTakeWaiting(id, f, *r, 0) || carrierTakeWaiting(id, f, *r, last)) {
                if (Road* mr = network_.mutableRoad(f.road)) mr->load = std::min(255, mr->load + 1);
                carrierStepToward(f, *r);
            } else if (Road* mr = network_.mutableRoad(f.road)) {
                mr->load = std::max(0, mr->load - 10);
            }
            return;
        case kFetch: {
            if (f.roadIndex != f.target) return carrierStepToward(f, *r);
            Flag* fl = network_.mutableFlag(f.roadIndex == 0 ? r->startFlag : r->endFlag);
            u16 wid = kNone;
            for (u16& slot : fl->wares)
                if (slot != kNone && wares_[slot].carrier == id) {
                    wid = slot;
                    slot = kNone;
                    break;
                }
            if (wid == kNone) {  // gone meanwhile
                f.task = kIdle;
                f.target = (static_cast<int>(r->nodes.size()) + 1) / 2;
                return carrierStepToward(f, *r);
            }
            wares_[wid].flag = kNone;
            f.ware = wid;
            network_.countUse(f.road);  // busy roads get a donkey
            f.task = kCarry;
            f.target = f.roadIndex == 0 ? last : 0;
            return carrierStepToward(f, *r);
        }
        case kCarry: {
            u16 flagId = f.target == 0 ? r->startFlag : r->endFlag;
            Flag* fl = network_.mutableFlag(flagId);
            Ware& w = wares_[f.ware];
            // Its building may be gone meanwhile: then it is put down at the flag
            // and the destination round finds it a new one.
            const bool hasDestination = w.destination < buildings_.size() && buildings_[w.destination].used;
            bool intoBuilding = hasDestination && buildings_[w.destination].flag == flagId;
            // A full flag: a ware there going back along this road is swapped
            // for this one; with none, wait one node short of it.
            const bool full = !intoBuilding && freeSlot(*fl) < 0;
            const int back = full ? returnWareSlot(*fl, f.road) : -1;
            if (full && back < 0 && std::abs(f.target - f.roadIndex) <= 1 && f.roadIndex != f.target) return;
            if (f.roadIndex != f.target) return carrierStepToward(f, *r);
            if (intoBuilding) {
                f.task = kDeliver;
                figures_.walk(f, Dir::NorthWest);
                return;
            }
            if (full) {
                if (back < 0) return;  // wait on the flag
                const u16 other = fl->wares[static_cast<std::size_t>(back)];
                Ware& o = wares_[other];
                // A carrier on its way to fetch it is called off.
                if (o.carrier != kNone && o.carrier != id && o.carrier < figures_.all().size()) {
                    Figure& c = figures_.at(o.carrier);
                    if (c.used && c.task == kFetch) c.task = kIdle, c.target = (static_cast<int>(r->nodes.size()) + 1) / 2;
                }
                fl->wares[static_cast<std::size_t>(back)] = f.ware;
                w.flag = flagId;
                w.carrier = kNone;
                if (!hasDestination) w.destination = kNone;
                auto route = hasDestination ? network_.nextRoadToward(flagId, buildings_[w.destination].flag) : std::nullopt;
                w.nextRoad = route ? *route : kNone;
                o.flag = kNone;
                o.carrier = id;
                f.ware = other;
                network_.countUse(f.road);
                f.target = f.roadIndex == 0 ? last : 0;
                return carrierStepToward(f, *r);
            }
            int slot = freeSlot(*fl);
            if (slot < 0) return;  // wait on the flag
            fl->wares[static_cast<std::size_t>(slot)] = f.ware;
            w.flag = flagId;
            w.carrier = kNone;
            if (!hasDestination) w.destination = kNone;
            auto route = hasDestination ? network_.nextRoadToward(flagId, buildings_[w.destination].flag) : std::nullopt;
            w.nextRoad = route ? *route : kNone;
            f.ware = kNone;
            return carrierAfterDrop(id, f, *r);
        }
        case kDeliver:
            deliver(f.ware);
            f.ware = kNone;
            f.task = kReturn;
            figures_.walk(f, Dir::SouthEast);
            return;
        case kReturn:
            return carrierAfterDrop(id, f, *r);
        default: return;
    }
}

void Game::builderReady(u16 id, Figure& f) {
    (void)id;
    switch (f.state) {
        case FigureState::GoingToSite: {
            f.state = FigureState::Building;
            Building& site = buildings_[f.building];
            site.builderPresent = true;
            // From the door to the type's first spot (byte 17 of its record).
            const std::size_t rec = static_cast<std::size_t>(((nations_[static_cast<std::size_t>(site.player % 8)] & 3) * 32 + site.type % 32) * 36);
            site.builderSpot = static_cast<u8>(std::min<int>(5, exeTableU8(ExeTable::BuildingSpots, rec + 17)));
            f.offX = f.offY = 0, f.spot = 0xFF;
            return;
        }
        case FigureState::Building: return;  // the site's 48-step round does the work
        case FigureState::GoingHome:
            if (f.building < buildings_.size() && isStorehouse(buildings_[f.building])) ++buildings_[f.building].stock.people[kJobBuilder];
            else if (Building* store = storehouseOf(f.player)) ++store->stock.people[kJobBuilder];
            f = Figure{};
            return;
        default: return;
    }
}

}  // namespace s2
