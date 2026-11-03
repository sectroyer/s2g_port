#pragma once

#include "sim/network.h"

#include <deque>
#include <optional>
#include <vector>

namespace s2 {

// Walking as the original does it: a step to the next node starts with
// `distance = 256 - speed`; every simulation step subtracts the speed until 0.
// The speed depends on the altitude change of the step. See docs/rules/figures.md.
class WalkSpeed {
public:
    // Speed for a step from altitude `from` to altitude `to` (low 7 bits).
    int next(int from, int to);

private:
    int rotation_ = 0;  // shared by all figures, like the original's counter
};

enum class FigureJob : u8 { Carrier = 0 };

enum class FigureState : u8 {
    Idle,          // standing at `pos`
    GoingToRoad,   // walking from a storehouse to the road it will serve
    OnRoad,        // waiting on its road
};

struct Figure {
    bool used = false;
    int player = 0;
    FigureJob job = FigureJob::Carrier;
    FigureState state = FigureState::Idle;
    NodePos pos;                 // node it is at, or walking towards
    std::optional<Dir> walkDir;  // direction of the current step (arriving at pos)
    int distance = 0;            // left of the current step (0 = arrived)
    int speed = 0;
    std::deque<Dir> path;        // steps still to walk
    u16 road = kNone;            // road it serves (carriers)
};

// All settlers walking on the map.
class Figures {
public:
    Figures(World& world, RoadNetwork& network) : world_(world), network_(network) {}

    // A carrier for `road`: leaves the storehouse at `from` (a flag node),
    // walks along roads to the road's middle and stays there.
    std::optional<u16> sendCarrier(int player, NodePos from, u16 road);

    // One simulation step for every figure.
    void step();

    const std::vector<Figure>& all() const { return figures_; }

    // Directions along the road network from flag node `from` to the middle
    // node of `road` (flag-to-flag breadth-first search, then along the road).
    std::optional<std::vector<Dir>> pathToRoad(NodePos from, u16 road) const;

private:
    void startStep(Figure& f);

    World& world_;
    RoadNetwork& network_;
    WalkSpeed speed_;
    std::vector<Figure> figures_;
};

}  // namespace s2
