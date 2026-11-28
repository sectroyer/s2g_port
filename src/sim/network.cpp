// SPDX-License-Identifier: GPL-3.0-or-later
#include "sim/network.h"

#include <algorithm>

#include "sim/build_quality.h"
#include "world/map_objects.h"

namespace s2 {

std::optional<u16> RoadNetwork::flagAt(NodePos p) const {
    u16 o = world_.object(p);
    if ((o & 0xC000) != kObjectFlagOrBuilding) return std::nullopt;
    u16 id = o & 0x3FFF;
    if (id < flags_.size() && flags_[id].used && flags_[id].pos == world_.wrap(p.x, p.y)) return id;
    return std::nullopt;
}

std::optional<u16> RoadNetwork::addFlag(NodePos p, int player) {
    p = world_.wrap(p.x, p.y);
    auto id = static_cast<u16>(flags_.size());
    if (!placeFlag(world_, p, id)) return std::nullopt;
    Flag f;
    f.used = true;
    f.player = player;
    f.pos = p;
    flags_.push_back(f);
    // On a road: it becomes two roads joined at the new flag.
    for (std::size_t ri = 0; ri < roads_.size(); ++ri) {
        Road& r = roads_[ri];
        if (!r.used) continue;
        auto it = std::find(r.nodes.begin(), r.nodes.end(), p);
        if (it == r.nodes.end()) continue;
        const std::size_t k = static_cast<std::size_t>(it - r.nodes.begin());
        const u16 oldEnd = r.endFlag;
        // Directions at the new flag: back towards the start, on towards the end.
        const NodePos before = k == 0 ? flags_[r.startFlag].pos : r.nodes[k - 1];
        const NodePos after = k + 1 < r.nodes.size() ? r.nodes[k + 1] : flags_[oldEnd].pos;
        int dirBack = -1, dirOn = -1;
        for (int d = 0; d < kDirections; ++d) {
            if (world_.neighbour(p, static_cast<Dir>(d)) == before) dirBack = d;
            if (world_.neighbour(p, static_cast<Dir>(d)) == after) dirOn = d;
        }
        if (dirBack < 0 || dirOn < 0) break;
        const u16 second = allocRoad();
        Road& a = roads_[ri];  // allocRoad may have moved the table
        Road b;
        b.used = true;
        b.type = a.type;
        b.traffic = a.traffic;
        b.startFlag = id;
        b.endFlag = oldEnd;
        b.nodes.assign(a.nodes.begin() + static_cast<std::ptrdiff_t>(k + 1), a.nodes.end());
        a.nodes.resize(k);
        a.endFlag = id;
        // The old end flag's slot now leads to the new flag by the second road.
        for (int d = 0; d < kDirections; ++d)
            if (flags_[oldEnd].road[static_cast<std::size_t>(d)] == ri) {
                flags_[oldEnd].road[static_cast<std::size_t>(d)] = second;
                flags_[oldEnd].neighbourFlag[static_cast<std::size_t>(d)] = id;
            }
        for (int d = 0; d < kDirections; ++d)
            if (flags_[a.startFlag].road[static_cast<std::size_t>(d)] == ri) flags_[a.startFlag].neighbourFlag[static_cast<std::size_t>(d)] = id;
        Flag& nf = flags_[id];
        nf.road[static_cast<std::size_t>(dirBack)] = static_cast<u16>(ri);
        nf.neighbourFlag[static_cast<std::size_t>(dirBack)] = a.startFlag;
        nf.road[static_cast<std::size_t>(dirOn)] = second;
        nf.neighbourFlag[static_cast<std::size_t>(dirOn)] = oldEnd;
        roads_[second] = b;
        splits_.push_back({static_cast<u16>(ri), second, k});
        break;
    }
    return id;
}

RoadError RoadNetwork::addRoad(u16 startFlag, u16 endFlag, const std::vector<Dir>& steps, RoadType type, u16* outRoad) {
    if (startFlag == endFlag) return RoadError::SameFlag;
    if (!flag(startFlag) || !flag(endFlag) || steps.empty()) return RoadError::Invalid;
    bool haveFree = false;
    for (const Road& rr : roads_) haveFree = haveFree || !rr.used;
    if (!haveFree && roads_.size() >= kMaxRoads) return RoadError::NoRoadSlot;

    // Walk the steps; they must end on the end flag.
    Road r;
    r.used = true;
    r.type = type;
    r.startFlag = startFlag;
    r.endFlag = endFlag;
    NodePos p = flags_[startFlag].pos;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        p = world_.neighbour(p, steps[i]);
        if (i + 1 < steps.size()) r.nodes.push_back(p);
    }
    if (!(p == flags_[endFlag].pos)) return RoadError::Invalid;

    Dir startDir = steps.front();
    Dir endDir = opposite(steps.back());
    if (flags_[startFlag].neighbourFlag[static_cast<std::size_t>(startDir)] != kNone) return RoadError::StartDirTaken;
    if (flags_[endFlag].neighbourFlag[static_cast<std::size_t>(endDir)] != kNone) return RoadError::EndDirTaken;

    u16 id = allocRoad();
    flags_[startFlag].neighbourFlag[static_cast<std::size_t>(startDir)] = endFlag;
    flags_[startFlag].road[static_cast<std::size_t>(startDir)] = id;
    flags_[endFlag].neighbourFlag[static_cast<std::size_t>(endDir)] = startFlag;
    flags_[endFlag].road[static_cast<std::size_t>(endDir)] = id;
    roads_[id] = r;

    placeRoad(world_, flags_[startFlag].pos, steps, type);
    // Removable decorations on the road's nodes are cleared.
    for (NodePos n : roads_[id].nodes) {
        u16 o = world_.object(n);
        if (decodeMapObject(static_cast<u8>(o & 0xFF), static_cast<u8>(o >> 8)).removable) world_.setObject(n, 0);
    }
    if (outRoad) *outRoad = id;
    return RoadError::None;
}

u16 RoadNetwork::allocRoad() {
    // Lowest free record first, like the original's road table.
    for (std::size_t i = 0; i < roads_.size(); ++i)
        if (!roads_[i].used) return static_cast<u16>(i);
    roads_.emplace_back();
    return static_cast<u16>(roads_.size() - 1);
}

std::vector<Dir> RoadNetwork::stepsOf(const Road& r) const {
    std::vector<NodePos> path;
    path.push_back(flags_[r.startFlag].pos);
    path.insert(path.end(), r.nodes.begin(), r.nodes.end());
    path.push_back(flags_[r.endFlag].pos);
    std::vector<Dir> steps;
    for (std::size_t i = 0; i + 1 < path.size(); ++i)
        for (int d = 0; d < kDirections; ++d)
            if (world_.neighbour(path[i], static_cast<Dir>(d)) == path[i + 1]) {
                steps.push_back(static_cast<Dir>(d));
                break;
            }
    return steps;
}

bool RoadNetwork::removeRoad(u16 id) {
    if (!road(id)) return false;
    Road& r = roads_[id];
    for (u16 f : {r.startFlag, r.endFlag})
        for (int d = 0; d < kDirections; ++d)
            if (flags_[f].road[static_cast<std::size_t>(d)] == id) {
                flags_[f].road[static_cast<std::size_t>(d)] = kNone;
                flags_[f].neighbourFlag[static_cast<std::size_t>(d)] = kNone;
            }
    placeRoad(world_, flags_[r.startFlag].pos, stepsOf(r), RoadType::None);
    r = Road{};
    return true;
}

bool RoadNetwork::removeFlag(u16 id) {
    if (!flag(id)) return false;
    for (int d = 0; d < kDirections; ++d)
        if (flags_[id].road[static_cast<std::size_t>(d)] != kNone) removeRoad(flags_[id].road[static_cast<std::size_t>(d)]);
    NodePos p = flags_[id].pos;
    if ((world_.object(p) & 0xC000) == 0x8000) world_.setObject(p, 0);
    flags_[id] = Flag{};
    updateBuildQualityNeighbourhood(world_, p);
    return true;
}

void RoadNetwork::takeOverFlag(u16 id, int player) {
    if (!flag(id)) return;
    for (int d = 0; d < kDirections; ++d)
        if (flags_[id].road[static_cast<std::size_t>(d)] != kNone) removeRoad(flags_[id].road[static_cast<std::size_t>(d)]);
    flags_[id].player = player;
}

RoadError RoadNetwork::connect(u16 startFlag, NodePos target, RoadType type, u16* outRoad) {
    const Flag* s = flag(startFlag);
    if (!s) return RoadError::Invalid;
    target = world_.wrap(target.x, target.y);
    auto route = findRoadRoute(world_, s->pos, target, type);
    if (!route) return RoadError::Invalid;
    auto end = flagAt(target);
    if (!end) {
        end = addFlag(target, s->player);
        if (!end) return RoadError::Invalid;
    }
    return addRoad(startFlag, *end, *route, type, outRoad);
}

RoadError RoadNetwork::buildAlong(u16 startFlag, const std::vector<Dir>& steps, RoadType type, u16* outRoad) {
    const Flag* s = flag(startFlag);
    if (!s || steps.empty() || steps.size() > 100) return RoadError::Invalid;
    NodePos p = s->pos;
    std::vector<NodePos> seen{p};
    for (std::size_t i = 0; i < steps.size(); ++i) {
        p = world_.neighbour(p, steps[i]);
        if (std::find(seen.begin(), seen.end(), p) != seen.end()) return RoadError::Invalid;
        seen.push_back(p);
        if (i + 1 == steps.size()) break;
        // Intermediate nodes: passable, no road, no flag or building; on a
        // water way, open water without a road (as its route search).
        const bool may = type == RoadType::Sea ? (terrainMaskAround(world_, p) & terrain_mask::kAllWater) && world_.roads(p) == 0 && !isFlagOrBuildingAt(world_, p)
                                               : roadMayPass(world_, p);
        if (!may) return RoadError::Invalid;
    }
    auto end = flagAt(p);
    if (!end) {
        end = addFlag(p, s->player);
        if (!end) return RoadError::Invalid;
    }
    return addRoad(startFlag, *end, steps, type, outRoad);
}

std::optional<u16> RoadNetwork::nextRoadToward(u16 from, u16 to) const {
    auto r = route(from, to);
    if (!r) return std::nullopt;
    return r->first;
}

std::optional<int> RoadNetwork::routeCost(u16 from, u16 to) const {
    auto r = route(from, to);
    if (!r) return std::nullopt;
    return r->second;
}

std::vector<std::pair<u16, int>> RoadNetwork::flagsByCost(u16 from, int maxCost) const {
    std::vector<std::pair<u16, int>> out;
    if (!flag(from)) return out;
    constexpr int kInf = 1 << 30;
    std::vector<int> cost(flags_.size(), kInf);
    std::vector<bool> done(flags_.size(), false);
    cost[from] = 0;
    for (;;) {
        u16 best = kNone;
        for (std::size_t i = 0; i < cost.size(); ++i)
            if (!done[i] && cost[i] < kInf && (best == kNone || cost[i] < cost[best])) best = static_cast<u16>(i);
        if (best == kNone) return out;
        done[best] = true;
        out.emplace_back(best, cost[best]);
        const Flag& f = flags_[best];
        for (int d = 0; d < kDirections; ++d) {
            u16 n = f.neighbourFlag[static_cast<std::size_t>(d)];
            u16 r = f.road[static_cast<std::size_t>(d)];
            if (n == kNone || r == kNone || done[n]) continue;
            const Road& road = roads_[r];
            int c = cost[best] + static_cast<int>(road.nodes.size()) + 1;
            c += road.carrierArrived ? road.load : 10;
            int wares = 0;
            for (u16 w : flags_[n].wares) wares += w != kNone;
            if (wares > 4) c += wares - 3;
            if (c > maxCost || c >= cost[n]) continue;
            cost[n] = c;
        }
    }
}

std::optional<std::pair<u16, int>> RoadNetwork::route(u16 from, u16 to) const {
    if (!flag(from) || !flag(to)) return std::nullopt;
    if (from == to) return std::pair<u16, int>{kNone, 0};
    constexpr int kMaxCost = 250;
    constexpr int kInf = 1 << 30;
    // Cheapest-first search from `from`, remembering the first road taken.
    std::vector<int> cost(flags_.size(), kInf);
    std::vector<u16> firstRoad(flags_.size(), kNone);
    std::vector<bool> done(flags_.size(), false);
    cost[from] = 0;
    for (;;) {
        u16 best = kNone;
        for (std::size_t i = 0; i < cost.size(); ++i)
            if (!done[i] && cost[i] < kInf && (best == kNone || cost[i] < cost[best])) best = static_cast<u16>(i);
        if (best == kNone) return std::nullopt;
        if (best == to) return std::pair<u16, int>{firstRoad[to], cost[to]};
        done[best] = true;
        const Flag& f = flags_[best];
        for (int d = 0; d < kDirections; ++d) {
            u16 n = f.neighbourFlag[static_cast<std::size_t>(d)];
            u16 r = f.road[static_cast<std::size_t>(d)];
            if (n == kNone || r == kNone || done[n]) continue;
            const Road& road = roads_[r];
            int c = cost[best] + static_cast<int>(road.nodes.size()) + 1;
            c += road.carrierArrived ? road.load : 10;  // no carrier yet: +10
            int wares = 0;
            for (u16 w : flags_[n].wares) wares += w != kNone;
            if (wares > 4) c += wares - 3;  // crowded flag
            if (c > kMaxCost || c >= cost[n]) continue;
            cost[n] = c;
            firstRoad[n] = best == from ? r : firstRoad[best];
        }
    }
}

bool RoadNetwork::countUse(u16 id) {
    Road* r = mutableRoad(id);
    if (!r || r->type != RoadType::Normal || r->donkey != kNone) return false;
    if (++r->traffic < 100) return false;
    r->type = RoadType::Donkey;
    placeRoad(world_, flags_[r->startFlag].pos, stepsOf(*r), RoadType::Donkey);
    for (u16 f : {r->startFlag, r->endFlag})
        if (flags_[f].type == 1) flags_[f].type = 2;
    return true;
}

void RoadNetwork::decayTraffic() {
    for (Road& r : roads_)
        if (r.used && r.type == RoadType::Normal && r.traffic > 0) --r.traffic;
}

}  // namespace s2
