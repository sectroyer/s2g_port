// SPDX-License-Identifier: GPL-3.0-or-later
#include "sim/roads.h"

#include "sim/build_quality.h"
#include "world/map_objects.h"
#include "world/terrain.h"

namespace s2 {

namespace {

// Per terrain group: may be walked on / carries ships (bytes 8 and 10 of the
// group table the game uses for these tests).
constexpr bool kWalkable[kTerrainGroups] = {true, true, true, true, false, false, true,
                                            false, true, true, true, false, false, false};
constexpr bool kShipWater[kTerrainGroups] = {false, false, false, false, false, false, false,
                                             true, false, false, false, false, false, false};

constexpr u8 kQualityImpassable = 0x10;
constexpr u8 kQualityRoad = 0x40;

bool walkable(u8 terrain) { return kWalkable[terrainInfo(terrain).group % kTerrainGroups]; }
bool shipWater(u8 terrain) { return kShipWater[terrainInfo(terrain).group % kTerrainGroups]; }

// Directions whose segment is stored at the other end.
bool storedAtNeighbour(Dir d) { return d == Dir::West || d == Dir::NorthWest || d == Dir::NorthEast; }

}  // namespace

bool roadMayPass(const World& w, NodePos p) {
    if (!nodePassable(w, p) || nodeHasRoad(w, p) || w.roads(p) != 0) return false;
    const u16 o = w.object(p);
    if ((o & 0xC000) == 0x4000 || (o & 0xC000) == 0x8000) return false;  // a building or a flag
    if (!(o & 0x8000)) return true;
    const MapObject m = decodeMapObject(static_cast<u8>(o & 0xFF), static_cast<u8>(o >> 8));
    // Like building quality's "no road" bit: decorations that do not block
    // building stay under the road, removable ones are cleared by it.
    return m.kind == MapObjectKind::Decoration && (m.removable || !m.blocksBuilding);
}

Dir opposite(Dir d) { return static_cast<Dir>((static_cast<int>(d) + 3) % kDirections); }

RoadType roadSegment(const World& w, NodePos p, Dir d) {
    if (storedAtNeighbour(d)) return roadSegment(w, w.neighbour(p, d), opposite(d));
    return static_cast<RoadType>((w.roads(p) >> road_bits::shiftFor(d)) & 3);
}

// Triangle k of trianglesAround() and k+1 flank direction k.
bool landStepPossible(const World& w, NodePos p, Dir d) {
    auto t = w.trianglesAround(p);
    int k = static_cast<int>(d);
    return walkable(t[static_cast<std::size_t>(k)]) || walkable(t[static_cast<std::size_t>((k + 1) % 6)]);
}

bool seaStepPossible(const World& w, NodePos p, Dir d) {
    auto t = w.trianglesAround(p);
    int k = static_cast<int>(d);
    return shipWater(t[static_cast<std::size_t>(k)]) && shipWater(t[static_cast<std::size_t>((k + 1) % 6)]);
}

bool nodeHasWalkableTerrain(const World& w, NodePos p) {
    for (u8 t : w.trianglesAround(p))
        if (walkable(t)) return true;
    return false;
}

bool nodePassable(const World& w, NodePos p) { return (w.quality(p) & kQualityImpassable) == 0; }
bool flagAllowed(const World& w, NodePos p) { return (w.quality(p) & kQualityNoFlag) == 0; }
bool nodeHasRoad(const World& w, NodePos p) { return (w.quality(p) & kQualityRoad) != 0; }

std::optional<std::vector<Dir>> findRoadRoute(const World& w, NodePos from, NodePos to, RoadType type, int maxSteps) {
    // Breadth-first search, distances marked per node; the game caps each
    // frontier at 1000 nodes.
    constexpr std::size_t kMaxFrontier = 1000;
    const auto size = static_cast<std::size_t>(w.width()) * static_cast<std::size_t>(w.height());
    std::vector<u8> dist(size, 0);  // 0 = unvisited, else distance + 1
    auto at = [&](NodePos p) -> u8& {
        return dist[static_cast<std::size_t>(p.y) * static_cast<std::size_t>(w.width()) + static_cast<std::size_t>(p.x)];
    };
    auto expandable = [&](NodePos p) {
        if (type == RoadType::Sea) {
            if (isFlagOrBuildingAt(w, p)) return true;
            return (terrainMaskAround(w, p) & terrain_mask::kAllWater) && w.roads(p) == 0;
        }
        return roadMayPass(w, p);
    };
    from = w.wrap(from.x, from.y);
    to = w.wrap(to.x, to.y);
    std::vector<NodePos> frontier{from}, next;
    at(from) = 1;
    bool found = false;
    for (int step = 1; step <= maxSteps && !frontier.empty() && !found; ++step) {
        next.clear();
        for (NodePos p : frontier) {
            for (int d = 0; d < kDirections && !found; ++d) {
                NodePos n = w.neighbour(p, static_cast<Dir>(d));
                if (at(n)) continue;
                if (n == to) {
                    at(n) = static_cast<u8>(step + 1);
                    found = true;
                } else if (expandable(n)) {
                    at(n) = static_cast<u8>(step + 1);
                    next.push_back(n);
                    if (next.size() >= kMaxFrontier) return std::nullopt;
                }
            }
            if (found) break;
        }
        frontier.swap(next);
    }
    if (!found) return std::nullopt;
    if (at(to) > kMaxRoadNodes) return std::nullopt;

    // Walk back from the target, always to a neighbour one step closer.
    std::vector<Dir> rev;
    NodePos p = to;
    while (!(p == from)) {
        u8 here = at(p);
        bool moved = false;
        for (int d = 0; d < kDirections; ++d) {
            NodePos n = w.neighbour(p, static_cast<Dir>(d));
            if (at(n) == here - 1) {
                rev.push_back(opposite(static_cast<Dir>(d)));
                p = n;
                moved = true;
                break;
            }
        }
        if (!moved) return std::nullopt;
    }
    return std::vector<Dir>(rev.rbegin(), rev.rend());
}

namespace {

// Marks a node as carrying a road of `type` (bits 6-7) and sets the
// mountain-road bit 0x40 of its downward terrain byte if any surrounding
// triangle is mountain.
void markRoadNode(World& w, NodePos p, u8 type) {
    w.setRoads(p, static_cast<u8>((w.roads(p) & 0x3F) | type << road_bits::kNodeShift));
    u8 down = static_cast<u8>(w.terrainDown(p) & ~kTerrainMountainRoad);
    if (terrainMaskAround(w, p) & terrain_mask::kAnyMountain) down |= kTerrainMountainRoad;
    w.setTerrain(p, w.terrainUp(p), down);
}

}  // namespace

void updateBuildQualityNeighbourhood(World& w, NodePos p) {
    // Node first, then NW, NE, E, SE, SW, W (the order the game uses).
    updateBuildQuality(w, p);
    NodePos c = w.neighbour(p, Dir::NorthWest);
    std::array<NodePos, 7> done{p};
    for (int d = 0; d < kDirections; ++d) {
        updateBuildQuality(w, c);
        done[static_cast<std::size_t>(d + 1)] = c;
        c = w.neighbour(c, static_cast<Dir>(d));
    }
    // Then the nodes whose south-east neighbour is one of these: what they
    // can take depends on whether that neighbour may now have a flag.
    for (NodePos q : done) updateBuildQuality(w, w.neighbour(q, Dir::NorthWest));
}

void placeRoad(World& w, NodePos from, const std::vector<Dir>& steps, RoadType type) {
    const auto t = static_cast<u8>(type);
    NodePos p = w.wrap(from.x, from.y);
    for (Dir d : steps) {
        markRoadNode(w, p, t);
        NodePos n = w.neighbour(p, d);
        NodePos owner = storedAtNeighbour(d) ? n : p;
        Dir stored = storedAtNeighbour(d) ? opposite(d) : d;
        int shift = road_bits::shiftFor(stored);
        w.setRoads(owner, static_cast<u8>((w.roads(owner) & ~(3 << shift)) | t << shift));
        markRoadNode(w, n, t);
        updateBuildQualityNeighbourhood(w, n);
        p = n;
    }
}

bool placeFlag(World& w, NodePos p, u16 id) {
    if (!flagAllowed(w, p) || isFlagOrBuildingAt(w, p)) return false;
    w.setObject(p, static_cast<u16>(kObjectFlagOrBuilding | (id & 0x3FFF)));
    updateBuildQualityAround(w, p, 2);
    return true;
}

void updateBuildQualityAround(World& w, NodePos p, int radius) {
    // Bounding rows/columns around p; quality of a node only depends on
    // nodes within 2 steps, so this region covers every change.
    // Twice: a node's sizes depend on whether its south-east neighbour may
    // take a flag, which this update may have just changed (rows further
    // down are only done after it in the first pass).
    for (int pass = 0; pass < 2; ++pass)
        for (int dy = -radius; dy <= radius; ++dy)
            for (int dx = -radius; dx <= radius; ++dx) updateBuildQuality(w, w.wrap(p.x + dx, p.y + dy));
}

}  // namespace s2
