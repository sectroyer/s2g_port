#include "sim/network.h"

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

}  // namespace s2
