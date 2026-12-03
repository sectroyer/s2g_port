// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sim/network.h"

#include <vector>

namespace s2 {

// A road being laid out step by step, before it is built: it starts at a flag,
// grows by route segments towards clicked nodes and can be taken back segment
// by segment. Building it is a BuildRoad command with these steps.
class RoadPlan {
public:
    RoadPlan(const World& world, const RoadNetwork& network, int player, NodePos startFlag, RoadType type = RoadType::Normal);

    // Adds the route from the current end to `target`; false (and no change)
    // if there is none on the player's land that keeps clear of the plan.
    // The node before the end (the game's step-back arrow) takes one step back.
    bool extendTo(NodePos target);
    // Takes back the last segment; false if there is none.
    bool undo();

    NodePos start() const { return nodes_.front(); }
    NodePos end() const { return nodes_.back(); }
    const std::vector<NodePos>& nodes() const { return nodes_; }
    const std::vector<Dir>& steps() const { return steps_; }
    bool empty() const { return steps_.empty(); }
    // True if the end is another flag (the road would be finished there).
    bool endsOnFlag() const;
    RoadType type() const { return type_; }

    // The game's limit for one road.
    static constexpr int kMaxNodes = 100;

private:
    const World& world_;
    const RoadNetwork& network_;
    int player_;
    RoadType type_;
    std::vector<NodePos> nodes_;     // start flag, then every node of the plan
    std::vector<Dir> steps_;
    std::vector<std::size_t> segmentEnds_;  // steps_.size() after each segment
};

}  // namespace s2
