// Wares, carriers and construction. See docs/rules/economy.md.
#include "sim/game.h"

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

u16 Game::storehouseIndexOf(int player) const {
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        const Building& b = buildings_[i];
        if (b.used && b.finished && b.player == player && b.type == kBuildingHeadquarters) return static_cast<u16>(i);
    }
    return kNone;
}

Building* Game::storehouseOf(int player) {
    for (Building& b : buildings_)
        if (b.used && b.finished && b.player == player && b.type == kBuildingHeadquarters) return &b;
    return nullptr;
}

std::optional<u16> Game::newWare(int player, int type, u16 flagId, u16 destination) {
    Flag* f = network_.mutableFlag(flagId);
    if (!f) return std::nullopt;
    int slot = freeSlot(*f);
    if (slot < 0) return std::nullopt;
    auto route = network_.nextRoadToward(flagId, buildings_[destination].flag);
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

// Storehouses send builders and materials to construction sites that can be
// reached by road, and wares that lost their way look for a new one.
void Game::dispatch() {
    for (std::size_t si = 0; si < buildings_.size(); ++si) {
        Building& site = buildings_[si];
        if (!site.used || site.finished) continue;
        Building* store = storehouseOf(site.player);
        if (!store) continue;
        const Flag* storeFlag = network_.flag(store->flag);
        if (!storeFlag || !network_.nextRoadToward(store->flag, site.flag)) continue;
        if (site.builder == kNone && store->stock.people[kJobBuilder] > 0) {
            auto path = figures_.pathBetweenFlags(storeFlag->pos, network_.flag(site.flag)->pos);
            if (path) {
                path->push_back(Dir::NorthWest);  // into the site
                site.builder = figures_.spawn(site.player, FigureJob::Builder, FigureState::GoingToSite, storeFlag->pos, *path);
                figures_.at(site.builder).building = static_cast<u16>(si);
                --store->stock.people[kJobBuilder];
            }
        }
        const BuildingTypeInfo& info = buildingType(site.type);
        for (int k = 0; k < 2; ++k) {
            int ware = k == 0 ? kWareBoards : kWareStones;
            if (site.ordered[static_cast<std::size_t>(k)] >= info.material(k) || store->stock.wares[static_cast<std::size_t>(ware)] <= 0) continue;
            if (!newWare(site.player, ware, store->flag, static_cast<u16>(si))) continue;
            ++site.ordered[static_cast<std::size_t>(k)];
            --store->stock.wares[static_cast<std::size_t>(ware)];
            break;  // one ware per site and round
        }
    }
    requestWorkers();
    supplyInputs();
    // Donkey roads without a donkey get one from the storehouse.
    for (std::size_t i = 0; i < network_.roadCount(); ++i) {
        Road* r = network_.mutableRoad(static_cast<u16>(i));
        if (!r || r->type != RoadType::Donkey || r->donkey != kNone || r->donkeyOnTheWay) continue;
        const Flag* start = network_.flag(r->startFlag);
        Building* store = start ? storehouseOf(start->player) : nullptr;
        if (!store || store->stock.people[29] <= 0) continue;
        const Flag* storeFlag = network_.flag(store->flag);
        auto id = storeFlag ? figures_.sendCarrier(start->player, storeFlag->pos, static_cast<u16>(i), FigureJob::Donkey) : std::nullopt;
        if (!id) continue;
        --store->stock.people[29];
        r->donkey = *id;
    }
    for (Ware& w : wares_)
        if (w.used && w.flag != kNone && w.nextRoad == kNone && w.carrier == kNone) {
            auto r = network_.nextRoadToward(w.flag, buildings_[w.destination].flag);
            if (r && *r != kNone) w.nextRoad = *r;
        }
}

void Game::figureReady(u16 id) {
    Figure& f = figures_.at(id);
    switch (f.state) {
        case FigureState::GoingToWork:
        case FigureState::GoingOut:
        case FigureState::Working:
        case FigureState::Returning: workerReady(id, f); return;  // building workers (any job, helpers too)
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
    } else if (b.type != kBuildingHeadquarters) {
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
    auto d = dirTo(world_, roadNode(network_, r, f.roadIndex), roadNode(network_, r, next));
    if (!d) return;
    f.roadIndex = next;
    figures_.walk(f, *d);
}

// Looks for a ware at road end `end` (0 or n + 1) that leaves by this road.
bool Game::carrierTakeWaiting(u16 id, Figure& f, const Road& r, int end) {
    u16 flagId = end == 0 ? r.startFlag : r.endFlag;
    const Flag* fl = network_.flag(flagId);
    for (u16 wid : fl->wares) {
        if (wid == kNone) continue;
        Ware& w = wares_[wid];
        if (w.nextRoad != f.road || w.carrier != kNone) continue;
        w.carrier = id;
        f.task = kFetch;
        f.target = end;
        return true;
    }
    return false;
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
        // Its road is gone: it returns to the storehouse's stock.
        if (f.ware != kNone) wares_[f.ware] = Ware{};
        if (Building* hq = storehouseOf(f.player)) ++hq->stock.people[static_cast<std::size_t>(f.job)];
        f = Figure{};
        return;
    }
    const int last = roadEnd(*r);
    if (f.state == FigureState::GoingToRoad) {
        f.state = FigureState::OnRoad;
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
            if (carrierTakeWaiting(id, f, *r, 0) || carrierTakeWaiting(id, f, *r, last)) carrierStepToward(f, *r);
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
            bool intoBuilding = buildings_[w.destination].used && buildings_[w.destination].flag == flagId;
            // A full flag: wait one node short of it.
            if (!intoBuilding && freeSlot(*fl) < 0 && std::abs(f.target - f.roadIndex) <= 1 && f.roadIndex != f.target) return;
            if (f.roadIndex != f.target) return carrierStepToward(f, *r);
            if (intoBuilding) {
                f.task = kDeliver;
                figures_.walk(f, Dir::NorthWest);
                return;
            }
            int slot = freeSlot(*fl);
            if (slot < 0) return;  // wait on the flag
            fl->wares[static_cast<std::size_t>(slot)] = f.ware;
            w.flag = flagId;
            w.carrier = kNone;
            auto route = network_.nextRoadToward(flagId, buildings_[w.destination].flag);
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
        case FigureState::GoingToSite: f.state = FigureState::Building; f.workTimer = 0; return;
        case FigureState::Building: {
            Building& b = buildings_[f.building];
            const BuildingTypeInfo& info = buildingType(b.type);
            int total = info.material(0) + info.material(1);
            int available = b.delivered[0] + b.delivered[1];
            if (b.built < available && ++b.work >= kWorkPerMaterial) {
                b.work = 0;
                ++b.built;
            }
            if (b.built < total) return;
            b.finished = true;
            b.builder = kNone;
            updateBuildQualityNeighbourhood(world_, {b.pos[0], b.pos[1]});
            // Back to the storehouse.
            f.state = FigureState::GoingHome;
            Building* store = storehouseOf(f.player);
            const Flag* siteFlag = network_.flag(b.flag);
            std::vector<Dir> path{Dir::SouthEast};
            if (store && siteFlag)
                if (auto p = figures_.pathBetweenFlags(siteFlag->pos, network_.flag(store->flag)->pos)) {
                    path.insert(path.end(), p->begin(), p->end());
                    path.push_back(Dir::NorthWest);
                }
            figures_.go(f, path);
            return;
        }
        case FigureState::GoingHome:
            if (Building* store = storehouseOf(f.player)) ++store->stock.people[kJobBuilder];
            f = Figure{};
            return;
        default: return;
    }
}

}  // namespace s2
