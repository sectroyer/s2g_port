// SPDX-License-Identifier: GPL-3.0-or-later
// Carrying on a game saved by the original game: its map layers are taken
// as they are; flags, roads and buildings are placed again through the port's
// own network, with the buildings' state, stocks and soldiers. Figures under
// way and wares in transit are not carried over: the port sends carriers to
// the roads at once and the economy starts again from the stocks.
// See docs/formats/original_save.md.
#include "sim/build_quality.h"
#include "sim/game.h"
#include "sim/territory.h"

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
    for (std::size_t i = 0; i < 7; ++i) nations_[i] = static_cast<u8>(save.control.players[i].nation & 3);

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
    std::unordered_map<u16, const OriginalTransport::Military*> militaryOf;
    for (const auto& m : t.military) militaryOf[m.building] = &m;
    for (const auto& ob : t.buildings) {
        auto fl = flagOf.find(ob.flag);
        if (fl == flagOf.end() || ob.type >= kBuildingTypes) continue;
        const NodePos pos = world_.neighbour(network_.flag(fl->second)->pos, Dir::NorthWest);
        const bool finished = (ob.status & 256) != 0;
        auto id = addBuilding(ob.owner, pos, ob.type, finished);
        if (!id) continue;
        Building& b = buildings_[*id];
        b.claimOrder = word(ob.raw, 26);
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
        if (auto m = militaryOf.find(ob.index); m != militaryOf.end()) {
            for (std::size_t r = 0; r < 5; ++r) b.soldiers[r] = m->second->ranks[r];
            b.zone = m->second->zone;
            b.occupied = m->second->present > 0;
        } else if (finished && !info.military() && ob.type != kBuildingHeadquarters && (ob.status & 4)) {
            b.workerHome = true;  // the worker is inside
        }
        if (ob.type == kBuildingHeadquarters) headquarters_.push_back({ob.owner, pos});
    }
    claimCounter_ = t.claimCounter;

    for (const auto& r : t.roads) {
        auto a = flagOf.find(r.startFlag), z = flagOf.find(r.endFlag);
        if (a == flagOf.end() || z == flagOf.end()) continue;
        std::vector<NodePos> nodes;
        for (const auto& n : r.nodes) nodes.push_back(world_.wrap(n[0], n[1]));
        const Flag* from = network_.flag(a->second);
        auto steps = stepsAlong(world_, from->pos, nodes, network_.flag(z->second)->pos);
        if (!steps) continue;
        const RoadType type = r.type == 2 ? RoadType::Donkey : r.type == 0 ? RoadType::Sea : RoadType::Normal;
        u16 road = kNone;
        if (network_.buildAlong(a->second, *steps, type, &road) != RoadError::None) continue;
        if (type != RoadType::Sea) figures_.sendCarrier(from->player, from->pos, road);
    }

    updateTerritory();
    updateBuildQualityAll(world_);
    computeSeas();
}

}  // namespace s2
