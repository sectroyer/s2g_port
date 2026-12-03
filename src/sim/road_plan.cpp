// SPDX-License-Identifier: GPL-3.0-or-later
#include "sim/road_plan.h"

#include <algorithm>

namespace s2 {

RoadPlan::RoadPlan(const World& world, const RoadNetwork& network, int player, NodePos startFlag, RoadType type)
    : world_(world), network_(network), player_(player), type_(type) {
    nodes_.push_back(world.wrap(startFlag.x, startFlag.y));
}

bool RoadPlan::endsOnFlag() const { return !empty() && network_.flagAt(end()).has_value(); }

bool RoadPlan::extendTo(NodePos target) {
    target = world_.wrap(target.x, target.y);
    if (target == end()) return false;
    if (endsOnFlag()) return false;  // already finished
    // The node before the end (the game's red step-back arrow): one step back.
    if (nodes_.size() >= 2 && target == nodes_[nodes_.size() - 2]) {
        nodes_.pop_back();
        steps_.pop_back();
        while (!segmentEnds_.empty() && segmentEnds_.back() > steps_.size()) segmentEnds_.pop_back();
        if (!steps_.empty() && (segmentEnds_.empty() || segmentEnds_.back() < steps_.size())) segmentEnds_.push_back(steps_.size());
        return true;
    }
    auto route = findRoadRoute(world_, end(), target, type_);
    if (!route) return false;
    if (static_cast<int>(steps_.size() + route->size()) >= kMaxNodes) return false;
    std::vector<NodePos> added;
    NodePos p = end();
    for (Dir d : *route) {
        p = world_.neighbour(p, d);
        // The plan may not cross itself (or come back to its start flag).
        if (std::find(nodes_.begin(), nodes_.end(), p) != nodes_.end()) return false;
        if (world_.owner(p) != player_ || world_.borderNode(p)) return false;
        added.push_back(p);
    }
    nodes_.insert(nodes_.end(), added.begin(), added.end());
    steps_.insert(steps_.end(), route->begin(), route->end());
    segmentEnds_.push_back(steps_.size());
    return true;
}

bool RoadPlan::undo() {
    if (segmentEnds_.empty()) return false;
    segmentEnds_.pop_back();
    std::size_t keep = segmentEnds_.empty() ? 0 : segmentEnds_.back();
    steps_.resize(keep);
    nodes_.resize(keep + 1);
    return true;
}

}  // namespace s2
