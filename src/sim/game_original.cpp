// SPDX-License-Identifier: GPL-3.0-or-later
// Carrying on a game saved by the original game: its map layers are taken
// as they are; flags, roads and buildings are placed again through the port's
// own network, with the buildings' state, stocks, soldiers, site progress and
// the wares lying at flags or being carried. Figures under way are not
// carried over: the port puts carriers on the roads at once.
// See docs/formats/original_save.md.
#include "core/exe_tables.h"
#include "sim/classic_ai.h"
#include "sim/build_quality.h"
#include "sim/game.h"
#include "sim/territory.h"

#include <algorithm>
#include <set>
#include <unordered_map>

namespace s2 {

namespace {

u16 word(const std::array<u8, 28>& b, std::size_t at) { return static_cast<u16>(b[at] | b[at + 1] << 8); }

// The directions leading through `nodes` from `from` to `to`, or nothing.
std::optional<std::vector<Dir>> stepsAlong(const World& w, NodePos from, const std::vector<NodePos>& nodes, NodePos to) {
    std::vector<Dir> steps;
    NodePos p = from;
    auto stepTo = [&](NodePos q) {
        for (int d = 0; d < kDirections; ++d)
            if (w.neighbour(p, static_cast<Dir>(d)) == q) {
                steps.push_back(static_cast<Dir>(d));
                p = q;
                return true;
            }
        return false;
    };
    for (NodePos q : nodes)
        if (!stepTo(q)) return std::nullopt;
    if (!stepTo(to)) return std::nullopt;
    return steps;
}

}  // namespace

Game::Game(const OriginalSave& save, std::uint32_t seed)
    : world_(save.world, save.control.landscape), network_(world_), figures_(world_, network_), rng_(seed) {
    const OriginalTransport& t = save.transport;
    tick_ = save.control.time;  // the game's clock counts steps too (about 8 a second)
    for (std::size_t i = 0; i < 7; ++i) nations_[i] = static_cast<u8>(save.control.players[i].nation & 3);
    // The computer players' leaders (their difficulty).
    for (std::size_t i = 0; i < 8; ++i)
        if (save.control.players[i].kind != 0) missionLeaders_[i] = save.control.players[i].leader;

    // The players' economy and military settings.
    for (std::size_t p = 0; p < settings_.size(); ++p) {
        PlayerSettings& ps = settings_[p];
        if (p < t.economy.size()) {
            const Bytes& e = t.economy[p];
            for (std::size_t b = 0; b < ps.weight.size(); ++b)
                for (std::size_t w = 0; w < ps.weight[b].size(); ++w) ps.weight[b][w] = e[31 * b + w];
            for (std::size_t w = 0; w < ps.construction.size(); ++w) ps.construction[w] = e[992 + w];
            for (std::size_t k = 0; k < ps.tools.size(); ++k) ps.tools[k] = e[1023 + k];
            for (std::size_t g = 0; g < ps.distribution.size(); ++g)
                for (std::size_t k = 0; k < ps.distribution[g].size(); ++k) ps.distribution[g][k] = e[1036 + 6 * g + k];
            for (std::size_t k = 0; k < ps.transport.size(); ++k) ps.transport[k] = e[1071 + k];
        }
        ps.military = t.militarySettings[p];
    }

    // The statistics as the game kept them (player block +342: per time span
    // 40 samples of 60 bytes, newest first: the 14 transport groups' wares
    // made, then land, buildings, inhabitants, merchandise, military, gold,
    // productivity and kills; +9981 the wares made since the last sample,
    // +10043 the gold, +10047 the kills).
    for (std::size_t p = 0; p < stats_.size() && p < t.playerBlocks.size(); ++p) {
        const Bytes& b = t.playerBlocks[p];
        if (b.size() < 10053) continue;
        auto u16at = [&](std::size_t o) { return static_cast<u16>(b[o] | b[o + 1] << 8); };
        auto u32at = [&](std::size_t o) { return static_cast<u32>(b[o] | b[o + 1] << 8 | b[o + 2] << 16 | static_cast<u32>(b[o + 3]) << 24); };
        PlayerStatistics& st = stats_[p];
        for (std::size_t s = 0; s < kStatScales; ++s) {
            for (std::size_t i = 0; i < kStatSamples; ++i) {
                const std::size_t at = 342 + 2400 * s + 60 * i;
                StatSample& sample = st.history[s][i];
                for (std::size_t g = 0; g < sample.produced.size(); ++g) sample.produced[g] = u16at(at + 2 * g);
                for (std::size_t k = 0; k < sample.value.size(); ++k) sample.value[k] = u32at(at + 28 + 4 * k);
            }
            st.samples[s] = static_cast<u16>(std::min<std::uint64_t>(kStatSamples, tick_ / static_cast<std::uint64_t>(kStatPeriod[s])));
        }
        for (std::size_t w = 0; w < st.producedSince.size(); ++w) st.producedSince[w] = u16at(9981 + 2 * w);
        st.gold = u32at(10043);
        st.kills = u32at(10047);
    }

    // Flags, buildings and roads are placed again below.
    for (int y = 0; y < world_.height(); ++y)
        for (int x = 0; x < world_.width(); ++x) {
            const NodePos p{x, y};
            const u16 o = world_.object(p);
            if ((o & 0xC000) == kObjectBuilding || (o & 0xC000) == kObjectFlagOrBuilding) world_.setObject(p, 0);
            world_.setRoads(p, 0);
        }

    updateBuildQualityAll(world_);

    std::unordered_map<u16, u16> flagOf;  // the save's flag -> the port's
    for (const auto& f : t.flags)
        if (auto id = network_.addFlag({f.x, f.y}, f.owner)) flagOf[f.index] = *id;

    // Buildings before roads, so that no road runs over a building's node.
    std::unordered_map<u16, const OriginalTransport::Store*> storeOf;
    for (const auto& st : t.stores) storeOf[st.building] = &st;
    std::unordered_map<u16, u16> buildingOf;  // the save's building -> the port's
    std::set<u16> workerComing;               // the port's buildings whose worker is on his way (status bit 1)
    std::unordered_map<u16, const OriginalTransport::Military*> militaryOf;
    for (const auto& m : t.military) militaryOf[m.building] = &m;
    for (const auto& ob : t.buildings) {
        auto fl = flagOf.find(ob.flag);
        if (fl == flagOf.end() || ob.type >= kBuildingTypes) continue;
        const NodePos pos = world_.neighbour(network_.flag(fl->second)->pos, Dir::NorthWest);
        const bool finished = (ob.status & 256) != 0;
        // The game goes by the owner of a building's flag (its byte +3 can
        // differ: a building taken over keeps its first owner's flag and land).
        const int owner = network_.flag(fl->second)->player;
        auto id = addBuilding(owner, pos, ob.type, finished);
        if (!id) continue;
        buildingOf[ob.index] = *id;
        if ((ob.status & 1) && !(ob.status & 16)) workerComing.insert(*id);
        Building& b = buildings_[*id];
        const BuildingTypeInfo& info0 = buildingType(ob.type);
        b.claimOrder = word(ob.raw, 26);
        b.builtBy = ob.raw[3];
        // Status bit 1024: production stopped (a military building: no gold coins).
        b.stopped = (ob.status & 1024) != 0;
        // What lies in a finished building (a workshop's wares, a military
        // building's coins): the low nibble of each input byte.
        if (finished && ob.type != kBuildingHeadquarters && !storeOf.count(ob.index))
            for (std::size_t k = 0; k < 4 && k < b.inputs.size(); ++k)
                if (buildingType(ob.type).input(static_cast<int>(k)) != 0xFF) b.inputs[k] = ob.raw[16 + k] & 15;
        // Byte +6: a workshop's productivity, a military building's promotion counter.
        if (finished && info0.military()) b.promotionCounter = std::min<int>(ob.raw[6], 100);
        else if (finished) b.productivity = std::min<int>(ob.raw[6], 100);
        const BuildingTypeInfo& info = buildingType(ob.type);
        if (ob.type == kBuildingHeadquarters)
            for (std::size_t r = 0; r < 5; ++r) {
                b.reserveWanted[r] = static_cast<u8>(ob.raw[20 + r] >> 4);
                b.reserveHeld[r] = static_cast<u8>(ob.raw[20 + r] & 15);
            }
        if (auto st = storeOf.find(ob.index); st != storeOf.end()) {
            for (std::size_t k = 0; k < st->second->wares.size() && k < b.stock.wares.size(); ++k) b.stock.wares[k] = st->second->wares[k];
            for (std::size_t k = 0; k < st->second->people.size() && k < b.stock.people.size(); ++k) b.stock.people[k] = st->second->people[k];
        }
        if (!finished) {
            // A site: per material (boards, stones) the high nibble of +16/+17
            // is what was ordered, the low nibble what lies there unused, +20/+21
            // what is built in; +5 the construction counter. Materials on their
            // way are not carried over, so they are ordered again.
            for (std::size_t k = 0; k < 2; ++k) {
                b.builtIn[k] = std::min<int>(ob.raw[20 + k], info.material(static_cast<int>(k)));
                b.delivered[k] = std::min<int>(b.builtIn[k] + (ob.raw[16 + k] & 15), info.material(static_cast<int>(k)));
                b.ordered[k] = b.delivered[k];
            }
            b.counter = ob.raw[5] == 0xFF || ob.raw[5] <= 9 ? ob.raw[5] : 0;
            // Status bit 4: its builder is at work there (as a figure he is not
            // in the save's list of walkers); he goes on where he is.
            if (ob.status & 4) {
                b.builder = figures_.spawn(owner, FigureJob::Builder, FigureState::Building, pos, {});
                Figure& f = figures_.at(b.builder);
                f.building = *id;
                f.offX = f.offY = 0, f.spot = 0xFF;
                b.builderPresent = true;
                const std::size_t rec = static_cast<std::size_t>(((nations_[static_cast<std::size_t>(owner % 8)] & 3) * 32 + ob.type % 32) * 36);
                b.builderSpot = static_cast<u8>(std::min<int>(5, exeTableU8(ExeTable::BuildingSpots, rec + 17)));
                // With its builder there the rest of its materials is ordered (as when he is sent).
                for (int k = 0; k < 2; ++k)
                    for (int n = b.ordered[static_cast<std::size_t>(k)]; n < info.material(k); ++n) {
                        addRequest(*id, k == 0 ? kWareBoards : kWareStones);
                        ++b.ordered[static_cast<std::size_t>(k)];
                    }
            }
        }
        if (auto m = militaryOf.find(ob.index); m != militaryOf.end()) {
            for (std::size_t r = 0; r < 5; ++r) b.soldiers[r] = m->second->ranks[r];
            b.zone = m->second->zone;
            b.recordOwner = static_cast<u8>(m->second->owner);
            b.militaryRecord = m->second->index;
            b.occupied = m->second->present > 0;
        } else if (finished && !info.military() && ob.type != kBuildingHeadquarters && (ob.status & 16)) {
            // Status bit 16: it has its worker (bit 4: inside just now). One out
            // at work is not carried over as a figure, so it is taken as inside.
            b.workerHome = true;
            b.workerRequested = true;  // it has its worker: none is to be sent
        }
        if (ob.type == kBuildingHeadquarters) headquarters_.push_back({owner, pos});
    }
    claimCounter_ = t.claimCounter;

    std::unordered_map<u16, u16> roadOf;  // the save's road -> the port's
    for (const auto& r : t.roads) {
        auto a = flagOf.find(r.startFlag), z = flagOf.find(r.endFlag);
        if (a == flagOf.end() || z == flagOf.end()) continue;
        std::vector<NodePos> nodes;
        for (const auto& n : r.nodes) nodes.push_back(world_.wrap(n[0], n[1]));
        const Flag* from = network_.flag(a->second);
        auto steps = stepsAlong(world_, from->pos, nodes, network_.flag(z->second)->pos);
        if (!steps) continue;
        // Kind 0 is a road whose carrier has not come yet, or a water way:
        // laid as a road where it can be, else as a water way.
        // A donkey road: state 6 (its type turns 2 only once its donkey is there).
        RoadType type = r.type == 2 || (r.state & 3) == 2 ? RoadType::Donkey : RoadType::Normal;
        u16 road = kNone;
        if (network_.buildAlong(a->second, *steps, type, &road) != RoadError::None) {
            if (r.type != 0) continue;
            type = RoadType::Sea;
            if (network_.buildAlong(a->second, *steps, type, &road) != RoadError::None) continue;
        }
        roadOf[r.index] = road;
        if (Road* rd = network_.mutableRoad(road)) rd->traffic = std::min(r.traffic, 100);
        if (type != RoadType::Sea) figures_.sendCarrier(from->player, from->pos, road);
        // A donkey road's donkey (walking it in the save, or on its way) goes on with it.
        if (type == RoadType::Donkey)
            if (auto donkey = figures_.sendCarrier(from->player, from->pos, road, FigureJob::Donkey))
                if (Road* rd = network_.mutableRoad(road)) rd->donkey = *donkey;
    }

    // Wares lying at flags (the chain from flag +30); they find their
    // destinations again in the next round. Wares being carried are not
    // carried over.
    std::unordered_map<u16, const Bytes*> wareOf;
    for (const auto& [i, rec] : t.wares.records) wareOf[i] = &rec;
    for (const auto& f : t.flags) {
        auto fl = flagOf.find(f.index);
        if (fl == flagOf.end()) continue;
        u16 w = f.firstWare;
        for (int guard = 0; w != 0xFFFF && guard < 8; ++guard) {
            auto it = wareOf.find(w);
            if (it == wareOf.end()) break;
            const Bytes& rec = *it->second;
            if (rec[0] < kWareTypes) newWare(f.owner, rec[0], fl->second, kNone);
            w = static_cast<u16>(rec[7] | rec[8] << 8);
        }
    }

    // Figures (18 bytes): +0 owner (bits 0-2), class (bits 3-5, 1 = on the
    // roads), walking (0x40); +1 job; +2/+4 the node (or 0xFFFF and the next
    // figure on the same node); +12 its road, +14 the ware it carries. The
    // figures themselves are not carried over: a carried ware is put down at
    // the nearer end of its road, and soldiers and builders walking the roads
    // go back into a storehouse of their owner.
    std::unordered_map<u16, const Bytes*> figureOf;
    for (const auto& [i, rec] : t.figures.records) figureOf[i] = &rec;
    auto word2 = [](const Bytes& b, std::size_t at) { return static_cast<u16>(b[at] | b[at + 1] << 8); };
    auto nodeOf = [&](const Bytes* f) -> std::optional<NodePos> {
        for (int guard = 0; f && guard < 64; ++guard) {
            if (word2(*f, 2) != 0xFFFF) return world_.wrap(word2(*f, 2), word2(*f, 4));
            auto it = figureOf.find(word2(*f, 4));
            f = it == figureOf.end() ? nullptr : it->second;
        }
        return std::nullopt;
    };
    // Settlers walking to a building for a request the game served (its
    // record names them, +6) go on to that building from where they are.
    std::unordered_map<u16, u16> targetOf;  // the save's figure -> the port's flag
    for (const auto& [i, r] : t.requests.records)
        if (r.size() >= 12 && r[3] == 3 && r[4] != 0xFF && r[4] != 3)
            if (auto fl = flagOf.find(word2(r, 0)); fl != flagOf.end() && word2(r, 6) != 0xFFFF) targetOf[word2(r, 6)] = fl->second;
    // The people the save's requests still wait for, by the port's flag and job.
    std::set<std::pair<u16, int>> waitingFor;
    for (const auto& [i, r] : t.requests.records)
        if (r.size() >= 12 && r[3] == 2)
            if (auto fl = flagOf.find(word2(r, 0)); fl != flagOf.end()) waitingFor.insert({fl->second, r[5]});
    // The workers the save's requests wait for (kind 2, a building's own
    // worker): asked for again, in the save's order, with their priority.
    // Builders the save's sites ask for (kind 2, +4 = 2): asked for again in
    // the same slots.
    {
        for (const auto& [i, r] : t.requests.records) {
            if (r.size() < 12 || r[3] != 2 || r[4] != 2 || r[5] != kJobBuilder) continue;
            auto fl = flagOf.find(word2(r, 0));
            if (fl == flagOf.end()) continue;
            const Flag* f = network_.flag(fl->second);
            const u16 o = f ? world_.object(world_.neighbour(f->pos, Dir::NorthWest)) : 0;
            if ((o & 0xC000) != kObjectBuilding || (o & 0x3FFF) >= buildings_.size()) continue;
            const Building& b = buildings_[o & 0x3FFF];
            if (b.used && !b.finished && b.builder == kNone && !b.builderPresent) addPersonRequest(static_cast<u16>(o & 0x3FFF), kJobBuilder, r[2], i);
        }
    }
    for (const auto& [i, r] : t.requests.records) {
        if (r.size() < 12 || r[3] != 2 || r[4] != 0) continue;
        auto fl = flagOf.find(word2(r, 0));
        if (fl == flagOf.end()) continue;
        const Flag* f = network_.flag(fl->second);
        const u16 o = f ? world_.object(world_.neighbour(f->pos, Dir::NorthWest)) : 0;
        if ((o & 0xC000) != kObjectBuilding || (o & 0x3FFF) >= buildings_.size()) continue;
        const auto bid = static_cast<u16>(o & 0x3FFF);
        Building& b = buildings_[bid];
        if (!b.used || !b.finished) continue;
        if (r[5] >= kJobPrivate && r[5] <= kJobGeneral && buildingType(b.type).military()) {
            // A soldier asked for: counted as coming, as the game does.
            addPersonRequest(bid, r[5], r[2], i);
            ++b.soldiersComing;
            continue;
        }
        if (b.workerHome || b.workerRequested || buildingType(b.type).workerJob() != r[5]) continue;
        addPersonRequest(bid, r[5], r[2], i);
        b.workerRequested = true;
    }
    auto goOn = [&](int owner, int job, NodePos at, u16 flagId) {
        const Flag* fl = network_.flag(flagId);
        if (!fl) return false;
        const u16 o = world_.object(world_.neighbour(fl->pos, Dir::NorthWest));
        if ((o & 0xC000) != kObjectBuilding || (o & 0x3FFF) >= buildings_.size()) return false;
        const auto bid = static_cast<u16>(o & 0x3FFF);
        Building& b = buildings_[bid];
        if (!b.used || b.player != owner) return false;
        const bool soldier = job >= kJobPrivate && job <= kJobGeneral;
        if (job == kJobBuilder ? b.finished || b.builder != kNone || b.builderPresent
                               : !b.finished || (soldier ? !buildingType(b.type).military() : b.workerHome || b.workerRequested))
            return false;
        auto path = offRoadPath(at, fl->pos, 120);
        if (!path) return false;
        path->push_back(Dir::NorthWest);
        if (job == kJobBuilder) {
            b.builder = figures_.spawn(owner, FigureJob::Builder, FigureState::GoingToSite, at, *path);
            figures_.at(b.builder).building = bid;
            // With the builder, the rest of the materials is ordered (as when he is sent).
            const BuildingTypeInfo& info = buildingType(b.type);
            for (int k = 0; k < 2; ++k)
                for (int n = b.ordered[static_cast<std::size_t>(k)]; n < info.material(k); ++n) {
                    addRequest(bid, k == 0 ? kWareBoards : kWareStones);
                    ++b.ordered[static_cast<std::size_t>(k)];
                }
            return true;
        }
        const u16 id = figures_.spawn(owner, static_cast<FigureJob>(job), FigureState::GoingToWork, at, *path);
        figures_.at(id).building = bid;
        if (soldier) ++b.soldiersComing;
        else b.workerRequested = true;
        return true;
    };
    for (const auto& [i, rec] : t.figures.records) {
        const int owner = rec[0] & 7, cls = (rec[0] >> 3) & 7, job = rec[1];
        // A planer (job 20), walking or levelling a site, goes home: the port's sites need none.
        if (job == 20 && owner < 7) {
            if (Building* store = storehouseOf(owner)) ++store->stock.people[20];
            continue;
        }
        if (owner >= 7) continue;
        if (cls == 2) {
            // Walking off-road to a building (or home): on to the building its
            // request names, else into a storehouse, as below.
            if (!(rec[0] & 0x40) || job >= kJobTypes) continue;
            if (auto tg = targetOf.find(i); tg != targetOf.end())
                if (auto at = nodeOf(&rec); at && goOn(owner, job, *at, tg->second)) continue;
            if (Building* store = storehouseOf(owner)) ++store->stock.people[static_cast<std::size_t>(job)];
            continue;
        }
        if (cls == 7) {
            // Stepping into a building (the game counts him there when he is
            // in): a soldier into his own occupied military building (a first
            // one, who would occupy it, is asked for again), anyone else into
            // a storehouse, as below.
            if (job >= kJobTypes) continue;
            if (job >= kJobPrivate && job <= kJobGeneral)
                if (auto at = nodeOf(&rec)) {
                    const u16 o = world_.object(*at);
                    if ((o & 0xC000) == kObjectBuilding && (o & 0x3FFF) < buildings_.size()) {
                        Building& b = buildings_[o & 0x3FFF];
                        if (b.used && b.finished && b.occupied && b.player == owner && buildingType(b.type).military()) {
                            ++b.soldiers[static_cast<std::size_t>(job - kJobPrivate)];
                            continue;
                        }
                    }
                }
            if (Building* store = storehouseOf(owner)) ++store->stock.people[static_cast<std::size_t>(job)];
            continue;
        }
        if (cls != 1) continue;
        const u16 ware = word2(rec, 14);
        if (ware != 0xFFFF) {
            auto w = wareOf.find(ware);
            auto rd = roadOf.find(word2(rec, 12));
            const Road* road = rd == roadOf.end() ? nullptr : network_.road(rd->second);
            auto at = nodeOf(&rec);
            // (State 5: carried; a carrier may also name a ware it is about to fetch.)
            if (w == wareOf.end() || (*w->second)[1] != 5 || !road || !at || (*w->second)[0] >= kWareTypes) continue;
            const NodePos a = network_.flag(road->startFlag)->pos, z = network_.flag(road->endFlag)->pos;
            const u16 to = world_.distance(*at, a) <= world_.distance(*at, z) ? road->startFlag : road->endFlag;
            if (!newWare(owner, (*w->second)[0], to, kNone)) newWare(owner, (*w->second)[0], to == road->startFlag ? road->endFlag : road->startFlag, kNone);
        } else if ((rec[0] & 0x40) && job < kJobTypes) {
            // Someone walking the roads. A worker or builder is on his way to a
            // building of his that has none and asks for none (the game's
            // request is gone once someone is sent): the nearest such goes on
            // getting him. Anyone else (a soldier, a settler going home) goes
            // into a storehouse, and the buildings ask for them again.
            if (auto at = nodeOf(&rec); at && (job == kJobBuilder || (job != kJobHelper && (job < kJobPrivate || job > kJobGeneral)))) {
                u16 best = kNone;
                int bestD = 1 << 30;
                for (std::size_t bi = 0; bi < buildings_.size(); ++bi) {
                    const Building& c = buildings_[bi];
                    if (!c.used || c.player != owner || waitingFor.count({c.flag, job})) continue;
                    // A worker goes to one of his job whose worker is on his way (status bit 1).
                    const bool wants = job == kJobBuilder ? !c.finished && c.builder == kNone && !c.builderPresent
                                                          : c.finished && !c.workerHome && !c.workerRequested && buildingType(c.type).workerJob() == job && workerComing.count(static_cast<u16>(bi));
                    if (!wants) continue;
                    const int d = world_.distance(*at, {c.pos[0], c.pos[1]});
                    if (d < bestD) best = static_cast<u16>(bi), bestD = d;
                }
                if (best != kNone && goOn(owner, job, *at, buildings_[best].flag)) continue;
            }
            if (Building* store = storehouseOf(owner)) ++store->stock.people[static_cast<std::size_t>(job)];
        }
    }

    updateTerritory();
    updateBuildQualityAll(world_);
    computeSeas();

    // Harbours (259 bytes, in the save's slots, which ships name): +0 the
    // building, +2/+64 wares and people waited for, +124/+186 what of them was
    // sent for, +246 the player, +247 the sea at each node around it, +253 the
    // waiting age, +254 an expedition being prepared, +256..258 its boards,
    // stones and builder. The seas are numbered afresh; the save's numbers
    // are mapped to the port's through the harbours' nodes.
    std::unordered_map<u8, u8> seaOf;  // the save's sea -> the port's
    for (const auto& [i, r] : t.harbours.records) {
        if (r.size() < 259 || word2(r, 0) == 0xFFFF) continue;
        auto bo = buildingOf.find(word2(r, 0));
        if (bo == buildingOf.end()) continue;
        Building& b = buildings_[bo->second];
        if (!b.used || !b.finished || b.type != 23) continue;
        if (harbours_.size() <= i) harbours_.resize(i + 1);
        Harbour& h = harbours_[i];
        h = Harbour{};
        h.used = true;
        h.building = bo->second;
        h.player = b.player;
        for (std::size_t k = 0; k < static_cast<std::size_t>(kWareTypes); ++k) h.forwardedW[k] = word2(r, 124 + 2 * k);
        for (std::size_t k = 0; k < static_cast<std::size_t>(kJobTypes); ++k) h.demandP[k] = word2(r, 64 + 2 * k), h.forwardedP[k] = word2(r, 186 + 2 * k);
        const NodePos home{b.pos[0], b.pos[1]};
        for (int k = 0; k < kDirections; ++k) {
            const NodePos p = world_.neighbour(home, static_cast<Dir>((k + 4) % 6));
            for (int d = 0; d < kDirections; ++d) {
                const u8 s = seaAt(world_.neighbour(p, static_cast<Dir>(d)));
                if (s != 0xFF) h.sea[static_cast<std::size_t>(k)] = s;
            }
            const u8 saved = r[247 + static_cast<std::size_t>(k)];
            if (saved != 0xFF && h.sea[static_cast<std::size_t>(k)] != 0xFF) seaOf[saved] = h.sea[static_cast<std::size_t>(k)];
        }
        h.age = r[253];
        h.expedition = r[254] != 0;
        if (h.expedition) {
            h.boards = r[256], h.stones = r[257], h.builder = r[258] != 0;
            // What it still lacks is asked for again.
            for (int n = h.boards; n < 4; ++n) addRequest(bo->second, kWareBoards);
            for (int n = h.stones; n < 6; ++n) addRequest(bo->second, kWareStones);
            if (!h.builder) personRequests_.push_back({bo->second, static_cast<u8>(kJobBuilder), kNone});
        }
        b.harbour = static_cast<u16>(i);
    }
    // Ships (170 bytes): +0 bits 0-2 1 unused, 2 sailing, 3 lying still, bits
    // 3-5 8 trade, 24 expedition, 32 making room; +1 the player; +2 its
    // figure (where it is); +4 a trade ship's harbour, or with +6 the node an
    // expedition sails to; +10/+72 its wares and people; +153 its sea;
    // +154 an expedition's six ways, +166 a colony can be founded; +168 its
    // number. A ship under way plans its way to the same place again.
    for (std::size_t p = 0; p < 8; ++p)
        if (t.playerBlocks[p].size() >= 10053) shipsBuilt_[p] = word2(t.playerBlocks[p], 10051);
    for (const auto& [i, r] : t.ships.records) {
        if (r.size() < 170 || (r[0] & 7) == 1 || r[1] >= 8) continue;
        auto fig = figureOf.find(word2(r, 2));
        auto at = fig == figureOf.end() ? std::nullopt : nodeOf(fig->second);
        if (!at) continue;
        Ship s;
        s.used = true;
        s.player = r[1];
        s.pos = s.from = *at;
        s.number = word2(r, 168);
        shipsBuilt_[static_cast<std::size_t>(s.player)] = std::max(shipsBuilt_[static_cast<std::size_t>(s.player)], s.number);
        if (auto sea = seaOf.find(r[153]); sea != seaOf.end()) s.sea = sea->second;
        for (int d = -1; d < kDirections && s.sea == 0xFF; ++d) s.sea = seaAt(d < 0 ? s.pos : world_.neighbour(s.pos, static_cast<Dir>((d + 4) % 6)));
        for (std::size_t k = 0; k < static_cast<std::size_t>(kWareTypes); ++k) s.wares[k] = word2(r, 10 + 2 * k);
        for (std::size_t k = 0; k < static_cast<std::size_t>(kJobTypes); ++k) s.people[k] = word2(r, 72 + 2 * k);
        const int mode = r[0] & 0x38;
        const bool underWay = (r[0] & 7) == 2;
        if (mode == 24) {
            s.mode = Ship::Mode::Expedition;
            if (underWay) {
                s.target = world_.wrap(word2(r, 4), word2(r, 6));
                s.sailing = planSea(s, s.target);
            } else {
                for (std::size_t k = 0; k < 6; ++k) s.sectors[k] = word2(r, 154 + 2 * k) == 1;
                s.canFound = word2(r, 166) == 1;
            }
        } else {
            // Trading (a ship making room lies still and trades again).
            const u16 hi = word2(r, 4);
            if (mode == 8 && hi < harbours_.size() && harbours_[hi].used && harbours_[hi].player == s.player) {
                s.harbour = hi;
                if (underWay)
                    if (auto l = landing(harbours_[hi], s.sea)) s.sailing = planSea(s, *l);
            }
        }
        if (ships_.size() <= i) ships_.resize(i + 1);
        ships_[i] = s;
    }

    // The statistics (player block +342: 4 time spans x 40 samples of 60
    // bytes, newest first), the wares made since the last sample, the coins
    // ever had and the enemy soldiers defeated.
    for (std::size_t p = 0; p < 8 && p < stats_.size(); ++p) {
        const Bytes& blk = t.playerBlocks[p];
        if (blk.size() < 10051) continue;
        auto u16at = [&](std::size_t o) { return static_cast<u16>(blk[o] | blk[o + 1] << 8); };
        auto u32at = [&](std::size_t o) { return static_cast<u32>(blk[o] | blk[o + 1] << 8 | blk[o + 2] << 16 | static_cast<u32>(blk[o + 3]) << 24); };
        PlayerStatistics& st = stats_[p];
        for (std::size_t sc = 0; sc < static_cast<std::size_t>(kStatScales); ++sc) {
            for (std::size_t i = 0; i < static_cast<std::size_t>(kStatSamples); ++i) {
                const std::size_t o = 342 + (sc * kStatSamples + i) * 60;
                StatSample& smp = st.history[sc][i];
                for (std::size_t k = 0; k < smp.produced.size(); ++k) smp.produced[k] = u16at(o + 2 * k);
                for (std::size_t k = 0; k < smp.value.size(); ++k) smp.value[k] = u32at(o + 28 + 4 * k);
            }
            st.samples[sc] = static_cast<u16>(std::min<std::uint64_t>(kStatSamples, save.control.time / static_cast<std::uint64_t>(kStatPeriod[sc]) + 1));
        }
        for (std::size_t k = 0; k < st.producedSince.size(); ++k) st.producedSince[k] = u16at(9981 + 2 * k);
        for (std::size_t k = 0; k < 32; ++k) typeProductivity_[p][k] = blk[9942 + k];
        st.gold = u32at(10043);
        st.kills = u32at(10047);
    }

    // The computer players' plans.
    auto mapped = [](const std::unordered_map<u16, u16>& m, u32 v, int none) {
        auto it = m.find(static_cast<u16>(v));
        return it == m.end() ? none : static_cast<int>(it->second);
    };
    for (std::size_t p = 0; p < 8; ++p) {
        const OriginalComputer& oc = save.computers[p];
        if (!oc.present || save.control.players[p].kind == 0) continue;
        ClassicAi& ai = classicAi_[p];
        ai = ClassicAi{};
        ai.player = static_cast<int>(p);
        ai.restored = true;
        // Field +o of a planner (its saved bytes start at +6).
        auto pw = [&](int id, int o) -> int {
            const Bytes& r = oc.planners[static_cast<std::size_t>(id)];
            const auto k = static_cast<std::size_t>(o - 6);
            return k + 1 < r.size() ? static_cast<s16>(r[k] | r[k + 1] << 8) : 0;
        };
        auto pd = [&](int id, int o) -> u32 {
            const Bytes& r = oc.planners[static_cast<std::size_t>(id)];
            const auto k = static_cast<std::size_t>(o - 6);
            return k + 3 < r.size() ? static_cast<u32>(r[k] | r[k + 1] << 8 | r[k + 2] << 16 | static_cast<u32>(r[k + 3]) << 24) : 0;
        };
        ai.expansion.counter = static_cast<u16>(pw(9, 6));
        ai.expansion.warehouseA = mapped(buildingOf, pd(9, 8), 0);
        ai.expansion.warehouseB = mapped(buildingOf, pd(9, 12), 0);
        ai.roads.counter = pw(10, 6);
        ai.roads.flag = mapped(flagOf, pd(10, 8), kNone);
        ai.storehouses.counter = pw(11, 6), ai.storehouses.cx = pw(11, 12), ai.storehouses.cy = pw(11, 14);
        if (oc.planners[12].size() > 1) ai.economy.big = oc.planners[12][1];
        ai.economy.cx = pw(12, 8), ai.economy.cy = pw(12, 10);
        ai.attacks.counterA = pw(13, 6);
        ai.attacks.iter = static_cast<u16>(pw(13, 8));  // a military record
        ai.attacks.counterB = pw(13, 10), ai.attacks.hqPlayer = pw(13, 12);
        ai.stock.counter = pw(14, 6);
        for (int c = 0; c < 9; ++c) {
            const auto k = static_cast<std::size_t>(c);
            ai.stock.queued[k] = pw(14, 8 + 2 * c), ai.stock.timer[k] = pw(14, 26 + 2 * c), ai.stock.cooldown[k] = pw(14, 44 + 2 * c);
        }
        for (int i = 0; i < 100 && oc.planners[14].size() >= 678; ++i) {
            auto& sl = ai.stock.slots[static_cast<std::size_t>(i)];
            sl.cat = oc.planners[14][static_cast<std::size_t>(56 + 6 * i)];
            sl.x = static_cast<s16>(pw(14, 62 + 6 * i + 2)), sl.y = static_cast<s16>(pw(14, 62 + 6 * i + 4));
        }
        ai.stock.applied = false;  // the game applies its start settings again after loading
        ai.stock.warehouse = mapped(buildingOf, pd(14, 664), 0);
        ai.defence.counter = pw(15, 6), ai.defence.cx = pw(15, 8), ai.defence.cy = pw(15, 10);
        ai.militaryCycle.mode = static_cast<int>(pd(17, 10)), ai.militaryCycle.countdown = static_cast<int>(pd(17, 14));
        ai.militaryCycle.set = static_cast<int>(pd(17, 22)), ai.militaryCycle.repick = static_cast<int>(pd(17, 26));

        // The jobs, in their slots. The game's part numbers become the port's.
        auto runner = [](u16 part) -> s16 {
            switch (part) {
                case 0: case 1: case 2: case 3: case 4: return static_cast<s16>(part);
                case 6: return 5;
                case 7: return 6;
                case 8: return 7;
                case 16: return 8;
                default: return -1;
            }
        };
        std::vector<bool> kept(300, false);
        for (const auto& oj : oc.jobs) {
            if (oj.type > 8 || oj.slot >= ai.jobs.size()) continue;  // (types 9 and 10 are never made)
            auto w = [&](std::size_t o) { return static_cast<int>(static_cast<s16>(oj.raw[o] | oj.raw[o + 1] << 8)); };
            auto u = [&](std::size_t o) { return static_cast<u16>(oj.raw[o] | oj.raw[o + 1] << 8); };
            ClassicJob& j = ai.jobs[oj.slot];
            j.used = true;
            j.type = static_cast<u8>(oj.type);
            j.flags = static_cast<u8>(u(0));
            j.parent = u(12), j.sibling = u(14), j.child = u(16);
            j.owner = runner(u(18)), j.handler = runner(u(20));
            auto words = [&](int first, std::size_t from, int n) {
                for (int k = 0; k < n; ++k) j.f[static_cast<std::size_t>(first + k)] = w(from + 2 * static_cast<std::size_t>(k));
            };
            switch (oj.type) {
                case 0: case 2: words(0, 26, 4); break;
                case 1: words(0, 26, 5), words(5, 36, 2), words(7, 48, 3), j.f[10] = w(56); break;
                case 3:
                    j.f[0] = mapped(flagOf, u(26), kNone), j.f[1] = mapped(flagOf, u(28), kNone);
                    j.f[2] = w(30), j.f[3] = w(32);
                    break;
                case 4: words(0, 26, 6), j.f[6] = static_cast<s32>(u(38) | u(40) << 16); break;
                case 5: words(0, 26, 5), j.f[5] = mapped(buildingOf, u(36), kNone); break;
                case 6: words(0, 26, 5); break;
                case 7: words(0, 26, 6); break;
                case 8: words(0, 26, 12); break;
            }
            kept[oj.slot] = true;
        }
        auto list = [&](const std::vector<u16>& from, std::vector<u16>& to) {
            for (u16 j : from)
                if (j < kept.size() && kept[j]) to.push_back(j);
        };
        list(oc.roots, ai.roots), list(oc.pending, ai.pending), list(oc.active, ai.active_), list(oc.kill, ai.kill);
        ai.rrCursor = oc.cursor;
    }
}

}  // namespace s2
