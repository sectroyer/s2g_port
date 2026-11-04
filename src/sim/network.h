// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sim/roads.h"

#include <array>
#include <optional>
#include <utility>
#include <vector>

namespace s2 {

constexpr u16 kNone = 0xFFFF;
constexpr int kMaxRoads = 8000;
constexpr int kFlagWareSlots = 8;  // wares a flag can hold

struct Flag {
    bool used = false;
    int player = 0;
    NodePos pos;
    std::array<u16, kDirections> neighbourFlag{kNone, kNone, kNone, kNone, kNone, kNone};
    std::array<u16, kDirections> road{kNone, kNone, kNone, kNone, kNone, kNone};
    std::array<u16, kFlagWareSlots> wares{kNone, kNone, kNone, kNone, kNone, kNone, kNone, kNone};
    u8 type = 1;  // 1 normal, 2 on a donkey road (drawn with the second flag sprites)
    template <typename A>
    void serialize(A& a) {
        io(a, used), io(a, player), io(a, pos), io(a, neighbourFlag), io(a, road), io(a, wares), io(a, type);
    }
};

struct Road {
    bool used = false;
    RoadType type = RoadType::Normal;
    u16 carrier = kNone;
    u16 donkey = kNone;    // second carrier on a busy road
    int traffic = 0;       // wares picked up; at 100 the road gets a donkey
    bool donkeyOnTheWay = false;
    bool carrierArrived = false;  // a carrier serves it (else routes add 10)
    int load = 0;                 // carriers' recent finds: +1 per ware found, -10 per empty look
    u16 startFlag = kNone;
    u16 endFlag = kNone;
    std::vector<NodePos> nodes;  // intermediate nodes (without the two flags)
    template <typename A>
    void serialize(A& a) {
        io(a, used), io(a, type), io(a, carrier), io(a, donkey), io(a, traffic), io(a, donkeyOnTheWay), io(a, carrierArrived), io(a, load);
        io(a, startFlag), io(a, endFlag), io(a, nodes);
    }
};

// Why creating a road failed (the game's error codes).
enum class RoadError : u8 { None = 0, SameFlag = 1, NoRoadSlot = 2, StartDirTaken = 3, EndDirTaken = 4, Invalid = 5 };

// Flags and roads of all players, linked like the original: every flag knows
// its neighbouring flag and road in each of the six directions.
class RoadNetwork {
public:
    explicit RoadNetwork(World& world) : world_(world) {}

    // Places a flag; nullopt if no flag is allowed there.
    // A flag at `p`; on a node of a road the road is split there into two
    // (see takeSplits).
    std::optional<u16> addFlag(NodePos p, int player);
    // Roads split since the last call: the old road now ends at the new flag
    // (its node `at`), `second` runs from there to the old end.
    struct Split {
        u16 road, second;
        std::size_t at;  // index of the new flag's node in the old road's nodes
    };
    std::vector<Split> takeSplits() { return std::exchange(splits_, {}); }

    // Creates a road from `startFlag` along `steps` that must end on `endFlag`.
    RoadError addRoad(u16 startFlag, u16 endFlag, const std::vector<Dir>& steps, RoadType type, u16* outRoad = nullptr);

    // Builds a road from a flag to a target node: route search, then the road
    // itself; places a flag at the target when it has none and one is allowed.
    RoadError connect(u16 startFlag, NodePos target, RoadType type, u16* outRoad = nullptr);

    // Builds a road from a flag along given steps (as laid out by the player):
    // every node on the way must take a road, the last one must be a flag or
    // allow one (it is placed then).
    RoadError buildAlong(u16 startFlag, const std::vector<Dir>& steps, RoadType type, u16* outRoad = nullptr);

    // Removes a road: unlinks both flags, then rewrites the road layer with
    // type 0 (clearing segments and node marks, updating building quality).
    bool removeRoad(u16 id);
    // Removes a flag with every road at it (its object is cleared).
    bool removeFlag(u16 id);
    // Hands a flag to another player (a captured building's flag); its roads go.
    void takeOverFlag(u16 id, int player);

    // Counts one ware picked up on a normal road; at 100 the road becomes a
    // donkey road (road layer type 2, its flags type 2). True when it did.
    bool countUse(u16 road);
    // Every 500 steps the traffic of normal roads goes down by one.
    void decayTraffic();
    Road* mutableRoad(u16 id) { return id < roads_.size() && roads_[id].used ? &roads_[id] : nullptr; }

    const Flag* flag(u16 id) const { return id < flags_.size() && flags_[id].used ? &flags_[id] : nullptr; }
    const Road* road(u16 id) const { return id < roads_.size() && roads_[id].used ? &roads_[id] : nullptr; }
    Flag* mutableFlag(u16 id) { return id < flags_.size() && flags_[id].used ? &flags_[id] : nullptr; }
    std::optional<u16> flagAt(NodePos p) const;

    // First road on the cheapest way from flag `from` to flag `to` (the game's
    // costs, see docs/rules/economy.md): kNone when already there, nullopt
    // when unreachable within the cost limit of 250.
    std::optional<u16> nextRoadToward(u16 from, u16 to) const;
    // Cost of that way (nullopt when unreachable within the limit).
    std::optional<int> routeCost(u16 from, u16 to) const;
    // Every flag reachable from `from` within `maxCost`, cheapest first, with
    // its cost (the same search and costs; `from` itself first, at 0).
    std::vector<std::pair<u16, int>> flagsByCost(u16 from, int maxCost) const;

    std::size_t flagCount() const { return flags_.size(); }
    template <typename A>
    void serialize(A& a) {
        io(a, flags_), io(a, roads_);
    }
    std::size_t roadCount() const { return roads_.size(); }

private:
    World& world_;
    std::vector<Flag> flags_;
    std::vector<Road> roads_;
    std::vector<Split> splits_;  // not saved: taken right away

    u16 allocRoad();
    std::vector<Dir> stepsOf(const Road& r) const;
    // The search behind nextRoadToward/routeCost: first road and cost.
    std::optional<std::pair<u16, int>> route(u16 from, u16 to) const;
};

}  // namespace s2
