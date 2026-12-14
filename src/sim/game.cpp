// SPDX-License-Identifier: GPL-3.0-or-later
#include "sim/game.h"

#include "sim/build_quality.h"
#include "sim/building_types.h"
#include "sim/territory.h"

#include <algorithm>

namespace s2 {

namespace {

struct Fnv {
    std::uint64_t h = 1469598103934665603ULL;
    void byte(u8 b) {
        h ^= b;
        h *= 1099511628211ULL;
    }
    void u16v(u16 v) { byte(static_cast<u8>(v)), byte(static_cast<u8>(v >> 8)); }
    void u32v(std::uint32_t v) { u16v(static_cast<u16>(v)), u16v(static_cast<u16>(v >> 16)); }
    void u64v(std::uint64_t v) { u32v(static_cast<std::uint32_t>(v)), u32v(static_cast<std::uint32_t>(v >> 32)); }
};

}  // namespace

Game::Game(const MapFile& map, std::uint32_t seed, int startGoods) : world_(map), network_(world_), figures_(world_, network_), rng_(seed) {
    // Each start position holds a headquarters: it claims land and has its
    // flag on the south-east node.
    for (std::size_t i = 0; i < 7; ++i) nations_[i] = static_cast<u8>(map.nation[i]);
    std::vector<TerritorySource> sources;
    for (const auto& s : world_.startPositions()) {
        if (s.player < 0 || s.player >= MapFile::kMaxPlayers) continue;
        sources.push_back({s.pos, s.player, buildingType(kBuildingHeadquarters).territoryRadius(), s.player});
        headquarters_.push_back({s.player, s.pos});
    }
    recomputeTerritory(world_, sources);
    updateBuildQualityAll(world_);
    // The headquarters and its flag are placed together.
    for (const auto& hq : headquarters_) {
        auto id = addBuilding(hq.player, hq.pos, kBuildingHeadquarters, true);
        if (!id) continue;
        Inventory& inv = buildings_[*id].stock;
        for (const StockEntry& e : headquartersStartStock()) {
            int n = e.count * startGoods;
            if (e.kind == 0) inv.wares[e.id] += n;
            else inv.people[e.id] += n;
        }
    }
    updateBuildQualityAll(world_);
    for (const auto& hq : headquarters_) reveal(hq.pos, buildingType(kBuildingHeadquarters).viewRadius(), hq.player);
    placeMapAnimals(map);
    computeSeas();
}

bool Game::buildingFits(NodePos pos, int type) const {
    BuildQuality q = qualityOf(world_.quality(pos));
    if (type == 23 && !harbourSite(pos)) return false;
    switch (buildingType(type).size()) {
        case 1: return q >= BuildQuality::Hut && q != BuildQuality::Mine;
        case 2: return q >= BuildQuality::House && q != BuildQuality::Mine;
        case 3: return q == BuildQuality::Mine;
        case 4: return q == BuildQuality::Castle;
        default: return false;
    }
}

std::optional<u16> Game::addBuilding(int player, NodePos pos, int type, bool finished) {
    pos = world_.wrap(pos.x, pos.y);
    // The building's flag is its south-east neighbour: reuse a flag there or place one.
    NodePos flagPos = world_.neighbour(pos, Dir::SouthEast);
    auto flag = network_.flagAt(flagPos);
    if (!flag) flag = network_.addFlag(flagPos, player);
    if (!flag) return std::nullopt;
    Building b;
    b.used = true;
    b.type = type;
    b.player = player;
    b.builtBy = static_cast<u8>(player);
    b.pos[0] = pos.x, b.pos[1] = pos.y;
    b.flag = *flag;
    b.finished = finished;
    // A headquarters wants one soldier of each rank in its reserve (the game's start).
    if (type == kBuildingHeadquarters) b.reserveWanted.fill(1), b.claimOrder = claimCounter_++;
    auto id = static_cast<u16>(buildings_.size());
    buildings_.push_back(b);
    world_.setObject(pos, static_cast<u16>(kObjectBuilding | id));
    // The way from the flag in: one step of normal road between the building
    // and its flag in the road layer, as the game writes it for every building.
    if (roadSegment(world_, pos, Dir::SouthEast) == RoadType::None) placeRoad(world_, pos, {Dir::SouthEast}, RoadType::Normal);
    updateBuildQualityNeighbourhood(world_, pos);
    updateBuildQualityNeighbourhood(world_, pos);
    return id;
}

void Game::startClassicAi(int player, int profile) {
    if (classicMap_.cells.empty()) classicMapInit(classicMap_, world_);
    ClassicAi& ai = classicAi_[static_cast<std::size_t>(player & 7)];
    if (ai.restored) {
        // A game saved by the original: the computer player goes on with its plans.
        ai.restored = false;
        ai.active = true;
        ai.profile = profile & 3;
        return;
    }
    classicAiStart(*this, ai, player & 7, profile);
}

void Game::submit(Command c, std::uint64_t atTick) {
    ScheduledCommand s{std::max(atTick, tick_), std::move(c)};
    // Keep the queue ordered by tick; equal ticks keep submission order.
    auto it = std::upper_bound(pending_.begin(), pending_.end(), s.tick,
                               [](std::uint64_t t, const ScheduledCommand& x) { return t < x.tick; });
    pending_.insert(it, std::move(s));
}

void Game::tick() {
    while (!pending_.empty() && pending_.front().tick <= tick_) {
        Command c = std::move(pending_.front().command);
        pending_.pop_front();
        execute(c);
    }
    // The game's rounds go by its step counter, which runs 0..11519 and is
    // two ahead of tick_ (it starts at 1 and counts up before the rounds);
    // its clock (the computer players') is one ahead.
    const std::uint64_t c = cycle(), clock = tick_ + 1;
    if (c % kDispatchPeriod == 0) {
        dispatch();
        serveRequests();
    }
    if ((c + 1) % 100 == 0) harbourRound();
    if (!ships_.empty()) shipsStep();
    while (!shots_.empty() && shots_.front().lands <= tick_) {
        const Shot s = shots_.front();
        shots_.erase(shots_.begin());
        shotLands(s);
    }
    if ((c + 2) % kProductionPeriod == 0) productionRound();
    growTrees();
    burnSweep();
    if ((c + 1) % 2 == 0) advanceBuildingAnimations();
    buildersStep();
    if (mission_.active && (c + 6) % 20 == 0) checkMission();
    if (!over_ && (c + 1) % 160 == 0) checkObjective();
    if ((c + 1) % 400 == 0) storeTypeProductivity();
    // The game's computer players: the map view (4 cells a step), each player every 10 steps.
    if (std::any_of(classicAi_.begin(), classicAi_.end(), [](const ClassicAi& a) { return a.active; })) {
        for (int k = 0; k < 4; ++k) classicMapStep(classicMap_, world_);
        for (ClassicAi& a : classicAi_)
            if (a.active && static_cast<int>(clock % 10) == a.player) classicAiTick(*this, a, clock);
        if ((c + 7) % 480 == 0)
            for (const ClassicAi& a : classicAi_)
                if (a.active) classicAdjustTools(*this, a.player);
    }
    // Soldiers on their way look around them (radius 4).
    if (tick_ % 8 == 0)
        for (const Figure& f : figures_.all())
            if (f.used && f.player < 2 &&
                (f.state == FigureState::Attacking || f.state == FigureState::Fighting ||
                 (f.job == static_cast<FigureJob>(27) && f.building == kNone && f.state == FigureState::GoingOut)))
                reveal(f.pos, 4, f.player);  // soldiers on their way and scouts look around
    if ((c + 4) % 32 == 0) promoteSoldiers();
    fieldMeetings();
    if (tick_ % 2 == 0) interceptAttackers();
    if ((c + 7) % 8 == 0) spawnAnimals();
    if ((c + 1) % 500 == 0) network_.decayTraffic();
    if (c % 240 == 0) requestInputs();
    if ((c + 1) % 240 == 0) recruitRound();
    if ((c + 3) % 80 == 0) assignDestinations();
    for (int s = 0; s < kStatScales; ++s)
        if (tick_ == 0 || c % static_cast<std::uint64_t>(kStatPeriod[static_cast<std::size_t>(s)]) == 0) recordStatistics(s);
    // Soldiers in the field keep off each other's nodes (the game's rule).
    // Settlers walking off-road keep off nodes where soldiers fight.
    std::unordered_set<int> soldierAt, fightAt;
    for (const Figure& f : figures_.all())
        if (f.used && f.job >= static_cast<FigureJob>(kFirstSoldierJob) && f.job <= static_cast<FigureJob>(kFirstSoldierJob + 4) &&
            (f.state == FigureState::Attacking || f.state == FigureState::Fighting || f.state == FigureState::Defending || f.state == FigureState::Dying)) {
            soldierAt.insert(f.pos.y * world_.width() + f.pos.x);
            if (f.state == FigureState::Fighting) fightAt.insert(f.pos.y * world_.width() + f.pos.x);
        }
    figures_.setMayEnter([&](Figure& f, NodePos q) {
        const bool offRoad = f.state == FigureState::GoingOut || f.state == FigureState::Returning || f.state == FigureState::Lost;
        if (offRoad && !fightAt.empty()) {
            const NodePos w = world_.wrap(q.x, q.y);
            if (fightAt.count(w.y * world_.width() + w.x) && ++f.blocked < 60) return false;
            f.blocked = 0;
            return true;
        }
        return soldierMayEnter(f, q, soldierAt);
    });
    const std::vector<u16> readyNow = figures_.step();
    figures_.setMayEnter({});
    for (u16 id : readyNow) figureReady(id);
    // The people of buildings destroyed this step come out lost (made here,
    // where no one holds a figure).
    for (const LostSpawn& l : lostSpawns_) {
        const u16 fid = figures_.spawn(l.player, static_cast<FigureJob>(l.job), FigureState::Lost, l.pos, {});
        Figure& f = figures_.at(fid);
        f.player = l.player;
        becomeLost(f);
    }
    lostSpawns_.clear();
    ++tick_;
}

void Game::execute(const Command& c) {
    struct Visitor {
        Game& g;
        void operator()(const cmd::PlaceFlag& f) {
            if (g.world_.owner(f.pos) != f.player) return;
            g.network_.addFlag(f.pos, f.player);
            g.applyRoadSplits();
        }
        void operator()(const cmd::BuildRoad& r) {
            auto from = g.network_.flagAt(r.from);
            if (!from || g.network_.flag(*from)->player != r.player) return;
            auto route = r.steps.empty() ? findRoadRoute(g.world_, g.network_.flag(*from)->pos, r.to, r.type)
                                         : std::optional<std::vector<Dir>>(r.steps);
            if (!route) return;
            // Roads may only be built on the player's own land, off its edge.
            NodePos p = g.network_.flag(*from)->pos;
            for (Dir d : *route) {
                p = g.world_.neighbour(p, d);
                if (g.world_.owner(p) != r.player || g.world_.borderNode(p)) return;
            }
            u16 road = kNone;
            RoadError err = r.steps.empty() ? g.network_.connect(*from, r.to, r.type, &road)
                                            : g.network_.buildAlong(*from, r.steps, r.type, &road);
            g.applyRoadSplits();  // a road ending on another road splits it
            if (err != RoadError::None) return;
            g.sendRoadCarrier(road);
        }
        void operator()(const cmd::PlaceBuilding& b) {
            if (b.type < 0 || b.type >= kBuildingTypes || b.type == kBuildingHeadquarters) return;
            if (!g.buildingAllowed(b.player, b.type)) return;
            if (g.world_.owner(b.pos) != b.player || !g.buildingFits(b.pos, b.type)) return;
            g.addBuilding(b.player, b.pos, b.type, false);
        }
        void operator()(const cmd::Attack& a) { g.attack(a); }
        void operator()(const cmd::SendGeologist& c) { g.sendGeologist(c); }
        void operator()(const cmd::SendScout& c) { g.sendScout(c); }
        void operator()(const cmd::SetDistribution& c) { g.settings_[static_cast<std::size_t>(c.player & 7)].setDistribution(c.group, c.slot, c.value); }
        void operator()(const cmd::SetTransportRank& c) { g.settings_[static_cast<std::size_t>(c.player & 7)].setTransportRank(c.group, c.rank); }
        void operator()(const cmd::SetMilitary& c) {
            if (c.setting < 0 || c.setting >= kMilitarySettings) return;
            g.settings_[static_cast<std::size_t>(c.player & 7)].military[static_cast<std::size_t>(c.setting)] = static_cast<u8>(std::clamp(c.value, 0, 100));
        }
        void operator()(const cmd::SetTool& c) {
            if (c.tool < 0 || c.tool >= kToolTypes) return;
            g.settings_[static_cast<std::size_t>(c.player & 7)].tools[static_cast<std::size_t>(c.tool)] = static_cast<u8>(std::clamp(c.value, 0, 100));
        }
        void operator()(const cmd::DestroyBuilding& d) {
            u16 word = g.world_.object(g.world_.wrap(d.pos.x, d.pos.y));
            if ((word & 0xC000) != kObjectBuilding) return;
            u16 id = word & 0x3FFF;
            if (id >= g.buildings_.size() || !g.buildings_[id].used || g.buildings_[id].player != d.player) return;
            if (g.buildings_[id].type == kBuildingHeadquarters) return;  // the headquarters cannot be pulled down
            g.destroyBuilding(id);
            if (buildingType(g.buildings_[id].type).military()) {
                g.updateTerritory();
                g.resolveLandLoss();
            }
        }
        void operator()(const cmd::SetShipyardMode& c) {
            u16 word = g.world_.object(g.world_.wrap(c.pos.x, c.pos.y));
            if ((word & 0xC000) != kObjectBuilding) return;
            Building* b = (word & 0x3FFF) < g.buildings_.size() ? &g.buildings_[word & 0x3FFF] : nullptr;
            if (!b || !b->used || b->player != c.player || b->type != 16) return;
            b->shipMode = c.ships;
        }
        void operator()(const cmd::PrepareExpedition& c) { g.prepareExpedition(c); }
        void operator()(const cmd::SetStorehouse& c) {
            u16 word = g.world_.object(g.world_.wrap(c.pos.x, c.pos.y));
            if ((word & 0xC000) != kObjectBuilding || (word & 0x3FFF) >= g.buildings_.size()) return;
            Building& b = g.buildings_[word & 0x3FFF];
            if (!b.used || b.player != c.player || !g.isStorehouse(b)) return;
            const u8 f = c.flags & (Building::kStoreNot | Building::kStoreOut);
            if (c.people && c.index >= 0 && c.index < kJobTypes) b.storePeople[static_cast<std::size_t>(c.index)] = f;
            if (!c.people && c.index >= 0 && c.index < kWareTypes) b.storeWares[static_cast<std::size_t>(c.index)] = f;
        }
        void operator()(const cmd::SetReserve& c) {
            u16 word = g.world_.object(g.world_.wrap(c.pos.x, c.pos.y));
            if ((word & 0xC000) != kObjectBuilding || (word & 0x3FFF) >= g.buildings_.size()) return;
            Building& b = g.buildings_[word & 0x3FFF];
            if (!b.used || b.player != c.player || b.type != kBuildingHeadquarters || c.rank < 0 || c.rank >= 5) return;
            const auto r = static_cast<std::size_t>(c.rank);
            if (c.change > 0 && b.reserveWanted[r] < Building::kReserveMax) ++b.reserveWanted[r];
            if (c.change < 0 && b.reserveWanted[r] > 0) {
                // One less wanted: one held too many goes back into the stock.
                --b.reserveWanted[r];
                if (b.reserveHeld[r] > b.reserveWanted[r]) --b.reserveHeld[r], ++b.stock.people[static_cast<std::size_t>(kFirstSoldierJob + c.rank)];
            }
        }
        void operator()(const cmd::SetProduction& c) {
            u16 word = g.world_.object(g.world_.wrap(c.pos.x, c.pos.y));
            if ((word & 0xC000) != kObjectBuilding || (word & 0x3FFF) >= g.buildings_.size()) return;
            const u16 id = word & 0x3FFF;
            Building& b = g.buildings_[id];
            if (!b.used || b.player != c.player || !b.finished || g.isStorehouse(b)) return;
            b.stopped = c.stopped;
            // A military building's coins: what was asked for and not sent yet is called off.
            if (c.stopped && buildingType(b.type).military()) {
                for (WareRequest& r : g.requests_)
                    if (r.used && !r.person() && r.building == id && r.ware == 15) r.used = false;
                b.inputsOrdered.fill(0);
            }
        }
        void operator()(const cmd::ShipCommand& c) { g.steerShip(c); }
        void operator()(const cmd::RemoveFlag& r) {
            auto f = g.network_.flagAt(r.pos);
            if (!f || g.network_.flag(*f)->player != r.player) return;
            // A building's flag goes with its building.
            for (std::size_t i = 0; i < g.buildings_.size(); ++i)
                if (g.buildings_[i].used && g.buildings_[i].flag == *f) {
                    if (g.buildings_[i].type == kBuildingHeadquarters) return;
                    g.destroyBuilding(static_cast<u16>(i));
                }
            for (Ware& w : g.wares_)
                if (w.used && w.flag == *f) w = Ware{};
            g.loseWalkersAtFlag(*f);
            g.network_.removeFlag(*f);
        }
        void operator()(const cmd::RemoveRoad& r) {
            NodePos p = g.world_.wrap(r.node.x, r.node.y);
            for (std::size_t i = 0; i < g.network_.roadCount(); ++i) {
                const Road* road = g.network_.road(static_cast<u16>(i));
                if (!road) continue;
                const Flag* f = g.network_.flag(road->startFlag);
                if (!f || f->player != r.player) continue;
                if (std::find(road->nodes.begin(), road->nodes.end(), p) != road->nodes.end()) {
                    g.loseWalkersOn(static_cast<u16>(i));
                    g.network_.removeRoad(static_cast<u16>(i));
                    // Wares that were to leave by it look for another way.
                    for (Ware& w : g.wares_)
                        if (w.used && w.flag != kNone && w.nextRoad == i) w.nextRoad = kNone, w.carrier = kNone;
                    return;
                }
            }
        }
    };
    std::visit(Visitor{*this}, c);
}

Bytes Game::save() const {
    Writer w;
    u32 magic = kSaveMagic, version = kSaveVersion;
    w.raw(magic), w.raw(version);
    const_cast<Game*>(this)->serialize(w);  // writing does not change anything
    return std::move(w.out);
}

void Game::load(ByteSpan data) {
    Reader r{data};
    u32 magic = 0, version = 0;
    r.raw(magic), r.raw(version);
    if (magic != kSaveMagic) throw std::runtime_error("not a saved game");
    if (version < kOldestSaveVersion || version > kSaveVersion) throw std::runtime_error("saved game of another version");
    r.version = version;
    // What older saves do not have starts afresh.
    harbours_.clear(), ships_.clear(), shipsBuilt_ = {}, personRequests_.clear(), emergency_ = {}, shots_.clear(), team_ = {}, allied_ = {}, barriers_.clear();
    serialize(r);
    if (version < 20) recomputeBorders(world_);  // older saves miss some edge bits
    soundEvents_.clear();
    notices_.clear();
    computeSeas();
}

std::uint64_t Game::stateHash() const {
    Fnv h;
    h.u64v(tick_);
    h.u32v(rng_.state());
    h.u16v(static_cast<u16>(growthRow_));
    h.u16v(static_cast<u16>(growthCall_));
    h.u16v(static_cast<u16>(spawnX_));
    h.u16v(static_cast<u16>(burnRow_));
    h.u16v(static_cast<u16>(spawnY_));
    h.u16v(static_cast<u16>(fieldRow_ | fieldCount_ << 8 | fieldPhase_ << 12));
    for (int y = 0; y < world_.height(); ++y)
        for (int x = 0; x < world_.width(); ++x) {
            NodePos p{x, y};
            h.byte(world_.altitude(p));
            h.byte(world_.terrainUp(p));
            h.byte(world_.terrainDown(p));
            h.byte(world_.roads(p));
            h.u16v(world_.object(p));
            h.byte(world_.quality(p));
            h.byte(world_.owner(p));
            h.byte(world_.influence(p));
            h.byte(world_.resources(p));
            u8 seen = 0;
            for (int pl = 0; pl < 7; ++pl) seen = static_cast<u8>(seen | world_.seen(p, pl) << pl);
            h.byte(seen);  // every player's view (network play compares them all)
        }
    for (std::size_t i = 0; i < network_.flagCount(); ++i)
        if (const Flag* f = network_.flag(static_cast<u16>(i))) {
            h.u16v(static_cast<u16>(i));
            h.byte(static_cast<u8>(f->player));
            for (u16 r : f->road) h.u16v(r);
        }
    for (std::size_t i = 0; i < network_.roadCount(); ++i)
        if (const Road* r = network_.road(static_cast<u16>(i))) {
            h.u16v(static_cast<u16>(i));
            h.u16v(r->startFlag);
            h.u16v(r->endFlag);
            h.byte(static_cast<u8>(r->type));
            h.u16v(static_cast<u16>(r->traffic));
            h.byte(static_cast<u8>(r->load));
            h.byte(static_cast<u8>(r->carrierArrived));
            h.u16v(r->donkey);
        }
    for (const Figure& f : figures_.all()) {
        h.byte(static_cast<u8>(f.state));
        h.u16v(static_cast<u16>(f.pos.x));
        h.u16v(static_cast<u16>(f.pos.y));
        h.byte(static_cast<u8>(f.distance));
        h.byte(static_cast<u8>(f.speed));
        h.u16v(static_cast<u16>(f.path.size()));
    }
    for (const WareRequest& r : requests_) {
        if (!r.used) continue;
        h.u16v(r.building);
        h.byte(r.ware);
        h.byte(r.priority);
        h.byte(r.job);
    }
    for (const Ship& sh : ships_) {
        h.byte(static_cast<u8>(sh.used | sh.sailing << 1 | static_cast<int>(sh.mode) << 2));
        h.u16v(static_cast<u16>(sh.pos.x));
        h.u16v(static_cast<u16>(sh.pos.y));
        h.u16v(sh.harbour);
        h.u16v(static_cast<u16>(sh.load()));
    }
    for (const Harbour& hb : harbours_) {
        h.u16v(hb.building);
        h.byte(static_cast<u8>(hb.age));
    }
    for (const Ware& w : wares_) {
        h.byte(static_cast<u8>(w.used));
        h.byte(w.type);
        h.u16v(w.flag);
        h.u16v(w.carrier);
        h.u16v(w.destination);
        h.u16v(w.nextRoad);
    }
    for (const Figure& f : figures_.all()) {
        h.byte(f.task);
        h.byte(f.species);
        h.byte(static_cast<u8>(f.hp));
        h.u16v(f.animIndex);
        h.u16v(f.hunter);
        h.u16v(f.ware);
        h.u16v(static_cast<u16>(f.roadIndex));
    }
    for (const Building& b : buildings_) {
        h.byte(static_cast<u8>(b.finished));
        h.u16v(static_cast<u16>(b.builtIn[0] | b.builtIn[1] << 8));
        h.byte(static_cast<u8>(b.workerHome | b.waiting << 1 | b.workerRequested << 2));
        h.u16v(static_cast<u16>(b.waitCount));
        h.byte(static_cast<u8>(b.exhausted));
        for (u8 v : b.outputs) h.byte(v);
        for (int v : b.inputs) h.byte(static_cast<u8>(v));
        for (int v : b.inputsOrdered) h.byte(static_cast<u8>(v));
        for (int v : b.soldiers) h.byte(static_cast<u8>(v));
        h.byte(static_cast<u8>(b.soldiersComing | b.occupied << 7));
        h.byte(static_cast<u8>(b.defendersOut));
        h.byte(static_cast<u8>(b.promotionCounter));
        h.u16v(b.animIndex);
        h.u16v(static_cast<u16>(b.counter));
        for (int v : b.delivered) h.u16v(static_cast<u16>(v));
        for (int v : b.stock.wares) h.u16v(static_cast<u16>(v));
        for (int v : b.stock.people) h.u16v(static_cast<u16>(v));
        h.byte(static_cast<u8>(b.type));
        h.byte(static_cast<u8>(b.player));
        h.u16v(static_cast<u16>(b.pos[0]));
        h.u16v(static_cast<u16>(b.pos[1]));
    }
    return h.h;
}

}  // namespace s2
