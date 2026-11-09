// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sim/network.h"

#include <deque>
#include <functional>
#include <optional>
#include <vector>

namespace s2 {

// Walking as the original does it: a step to the next node starts with
// `distance = 256 - speed`; every simulation step subtracts the speed until 0.
// The speed depends on the altitude change of the step. See docs/rules/figures.md.
// The speed of the game's short fixed steps (doors, a soldier walking up to
// its opponent).
constexpr int kFixedStepSpeed = 14;

class WalkSpeed {
public:
    // Speed for a step from altitude `from` to altitude `to` (low 7 bits).
    int next(int from, int to);

    template <typename A>
    void serialize(A& a) {
        io(a, rotation_);
    }

private:
    int rotation_ = 0;  // shared by all figures, like the original's counter
};

// Job ids are the game's (names: NAMES.ENG strings 120 + id).
enum class FigureJob : u8 { Carrier = 0, Woodcutter = 1, Forester = 3, Hunter = 6, Builder = 19, Donkey = 29, Animal = 0xF0 };

enum class FigureState : u8 {
    Idle,          // standing at `pos`
    GoingToRoad,   // walking from a storehouse to the road it will serve
    OnRoad,        // serving its road (carriers)
    GoingToSite,   // builder walking to a construction site
    Building,      // builder working on a site
    GoingHome,     // walking back to the headquarters
    Gone,          // entered a building; record unused
    GoingToWork,   // a worker walking from the headquarters to its building
    GoingOut,      // a worker walking off-road to where it works
    Working,       // working there (felling, planting...)
    Returning,     // walking back to its building
    Attacking,     // a soldier on its way to an enemy building, or at its flag
    Fighting,      // a soldier in a fight at a flag
    Defending,     // a defender stepping out of its building to its flag
    SoldierHome,   // a soldier walking back home (into a building or storehouse)
    CarryingOut,   // a workshop's worker taking its product out to the flag and back
    Dying,         // a soldier that lost its fight, falling (then gone)
    Lost,          // no storehouse in reach: wandering until one is found, or dying
    GoingToStore,  // walking into storehouse `building` (then gone, into its stock)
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
    int roadIndex = -1;          // position along the road: 0 = start flag ... n+1 = end flag
    u16 ware = kNone;            // ware carried
    u16 building = kNone;        // construction site (builders)
    int workTimer = 0;
    u8 task = 0;                 // job-specific sub-state
    u8 carryItem = 0xFF;         // ware graphic (CARRIER.BOB block) while carrying a product (0xFF: none)
    NodePos workPos;             // where a worker works
    u8 species = 0;              // animals; soldiers: 1 = an attacker already looked out for, 2 = an interceptor
    u16 hunter = 0xFFFF;         // animals: the hunter after it; hunters: their animal; soldiers: their opponent
    int hp = 0;                  // soldiers in a fight
    bool animating = false;      // playing a work animation
    u16 animIndex = 0, animBack = 0;
    int target = 0;              // carriers: road index it heads for; interceptors: the attacker they chase (-1 none)
    // Builders on their site: where they stand (pixels from the site's
    // node), the spot they head for (0..5) and the way they face.
    s8 offX = 0, offY = 0;
    u8 spot = 0xFF, face = 1;
    u16 home = 0xFFFF;           // soldiers: the military building they came from
    u8 blocked = 0;              // soldiers: steps waited for a taken node
    template <typename A>
    void serialize(A& a) {
        io(a, used), io(a, player), io(a, job), io(a, state), io(a, pos), io(a, walkDir), io(a, distance), io(a, speed), io(a, path);
        io(a, road), io(a, roadIndex), io(a, ware), io(a, building), io(a, workTimer), io(a, task), io(a, carryItem), io(a, workPos);
        io(a, species), io(a, hunter), io(a, hp), io(a, animating), io(a, animIndex), io(a, animBack), io(a, target);
        if (a.version >= 18) io(a, offX), io(a, offY), io(a, spot), io(a, face);
        if (a.version >= 23) io(a, home);
        if (a.version >= 26) io(a, blocked);
    }
};

// How a job is drawn (the game's per-nation job table): a block of JOBS.BOB
// and a body variant. Only the soldier blocks (jobs 22..27) differ by nation.
struct JobFigure {
    int item;
    int variant;
    int tool = 0xFF;  // ware a helper needs to become this job (255: none)
};
JobFigure jobFigure(int nation, int job);

// All settlers walking on the map.
class Figures {
public:
    Figures(World& world, RoadNetwork& network) : world_(world), network_(network) {}

    // A carrier for `road`: leaves the storehouse at `from` (a flag node),
    // walks along roads to the road's middle and stays there.
    std::optional<u16> sendCarrier(int player, NodePos from, u16 road, FigureJob job = FigureJob::Carrier);

    // A settler of `job` walking from flag node `from` along `path`.
    u16 spawn(int player, FigureJob job, FigureState state, NodePos from, std::vector<Dir> path);

    // One simulation step: advances walking figures; returns ids of figures
    // that are standing still (arrived or waiting) for the caller to decide.
    std::vector<u16> step();
    // The figures that walked onto a node (started a step there, or arrived
    // at the end of their way) in the last step().
    const std::vector<u16>& walkedOnto() const { return walkedOnto_; }
    // Whether a figure may step onto a node now (else it waits, its step not
    // begun); none set: always.
    void setMayEnter(std::function<bool(Figure&, NodePos)> f) { mayEnter_ = std::move(f); }

    const std::vector<Figure>& all() const { return figures_; }
    template <typename A>
    void serialize(A& a) {
        io(a, speed_), io(a, figures_);
    }
    Figure& at(u16 id) { return figures_[id]; }
    // Starts walking one step in direction `d`.
    void walk(Figure& f, Dir d);
    // Starts walking along `path`.
    void go(Figure& f, const std::vector<Dir>& path);
    // Path along roads between two flag nodes (shortest by node count).
    std::optional<std::vector<Dir>> pathBetweenFlags(NodePos from, NodePos to) const;

    // Directions along the road network from flag node `from` to the middle
    // node of `road` (flag-to-flag breadth-first search, then along the road).
    std::optional<std::vector<Dir>> pathToRoad(NodePos from, u16 road) const;

private:
    void startStep(Figure& f);

    World& world_;
    RoadNetwork& network_;
    WalkSpeed speed_;
    std::vector<u16> walkedOnto_;
    std::function<bool(Figure&, NodePos)> mayEnter_;
    std::vector<Figure> figures_;
};

}  // namespace s2
