// SPDX-License-Identifier: GPL-3.0-or-later
#include "sim/figures.h"
#include "sim/building_types.h"

#include "core/exe_tables.h"

#include <algorithm>

namespace s2 {

int WalkSpeed::next(int from, int to) {
    // The game's speeds up, level and down (4 values each, rotated for
    // variety), in the imported table.
    auto speed = [this](int k) { return exeTableU8(ExeTable::WalkSpeeds, static_cast<std::size_t>(4 * k + rotation_)); };
    rotation_ = (rotation_ + 1) & 3;
    int diff = (to & 0x7F) - (from & 0x7F);
    if (diff > 1) return speed(0);
    if (diff < -1) return speed(2);
    return speed(1);
}

JobFigure jobFigure(int nation, int job) {
    static constexpr u8 kItem[36] = {0,  5,  12, 8,  6,  7,  20, 13, 16, 17, 15, 10, 3,  14, 24, 11, 9,  18,
                                     4,  23, 22, 26, 30, 31, 32, 33, 34, 35, 25, 25, 13, 54, 55, 56, 57, 58};
    static constexpr u8 kVariant[36] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 0,
                                        1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1};
    static constexpr u8 kExtra[36] = {255, 17, 23, 21, 18, 19, 27, 24, 255, 26, 25, 19, 255, 255, 255, 22, 22, 16,
                                      20,  20, 21, 20, 255, 255, 255, 255, 255, 27, 20, 255, 24, 255, 255, 255, 255, 255};
    if (job < 0 || job >= 36) return {0, 0};
    int item = kItem[job];
    // Soldiers: Romans 30.., Vikings 36.., Japanese 42.., Africans 48...
    if (job >= 22 && job <= 27) item = 30 + 6 * (nation & 3) + (job - 22);
    return {item, kVariant[job], kExtra[job]};
}

namespace {

std::optional<Dir> directionBetween(const World& w, NodePos a, NodePos b) {
    for (int d = 0; d < kDirections; ++d)
        if (w.neighbour(a, static_cast<Dir>(d)) == b) return static_cast<Dir>(d);
    return std::nullopt;
}

}  // namespace

std::optional<std::vector<Dir>> Figures::pathToRoad(NodePos from, u16 roadId) const {
    const Road* road = network_.road(roadId);
    auto startFlag = network_.flagAt(from);
    if (!road || !startFlag) return std::nullopt;
    // Breadth-first search over flags; remember which road and direction led there.
    struct Prev {
        u16 flag = kNone;
        u16 road = kNone;
    };
    std::vector<Prev> prev(network_.flagCount());
    std::vector<bool> seen(network_.flagCount(), false);
    std::deque<u16> queue{*startFlag};
    seen[*startFlag] = true;
    u16 target = kNone;
    while (!queue.empty()) {
        u16 f = queue.front();
        queue.pop_front();
        if (f == road->startFlag || f == road->endFlag) {
            target = f;
            break;
        }
        const Flag* fl = network_.flag(f);
        for (int d = 0; d < kDirections; ++d) {
            u16 n = fl->neighbourFlag[static_cast<std::size_t>(d)];
            if (n == kNone || seen[n]) continue;
            seen[n] = true;
            prev[n] = {f, fl->road[static_cast<std::size_t>(d)]};
            queue.push_back(n);
        }
    }
    if (target == kNone) return std::nullopt;

    // Node list: storehouse flag ... target flag, then into the road to its middle.
    std::vector<u16> roadsBack;
    for (u16 f = target; f != *startFlag; f = prev[f].flag) roadsBack.push_back(prev[f].road);
    std::vector<NodePos> nodes{network_.flag(*startFlag)->pos};
    u16 at = *startFlag;
    for (auto it = roadsBack.rbegin(); it != roadsBack.rend(); ++it) {
        const Road* r = network_.road(*it);
        std::vector<NodePos> seg = r->nodes;
        bool forward = r->startFlag == at;
        if (!forward) std::reverse(seg.begin(), seg.end());
        nodes.insert(nodes.end(), seg.begin(), seg.end());
        at = forward ? r->endFlag : r->startFlag;
        nodes.push_back(network_.flag(at)->pos);
    }
    std::vector<NodePos> seg = road->nodes;
    if (road->startFlag != at) std::reverse(seg.begin(), seg.end());
    if (!seg.empty()) seg.resize((seg.size() + 1) / 2);  // up to the middle node
    nodes.insert(nodes.end(), seg.begin(), seg.end());

    std::vector<Dir> steps;
    for (std::size_t i = 0; i + 1 < nodes.size(); ++i) {
        auto d = directionBetween(world_, nodes[i], nodes[i + 1]);
        if (!d) return std::nullopt;
        steps.push_back(*d);
    }
    return steps;
}

std::optional<u16> Figures::sendCarrier(int player, NodePos from, u16 road, FigureJob job) {
    auto path = pathToRoad(from, road);
    if (!path) return std::nullopt;
    u16 id = spawn(player, job, FigureState::GoingToRoad, from, *path);
    Figure& f = figures_[id];
    f.road = road;
    // Index of the middle node it walks to (see pathToRoad).
    const Road* r = network_.road(road);
    f.roadIndex = static_cast<int>((r->nodes.size() + 1) / 2);
    if (r->nodes.empty()) f.roadIndex = 0;
    return id;
}

u16 Figures::spawn(int player, FigureJob job, FigureState state, NodePos from, std::vector<Dir> path) {
    Figure f;
    f.used = true;
    f.player = player;
    f.job = job;
    f.state = state;
    f.pos = world_.wrap(from.x, from.y);
    f.path.assign(path.begin(), path.end());
    for (std::size_t i = 0; i < figures_.size(); ++i)
        if (!figures_[i].used) {
            figures_[i] = f;
            return static_cast<u16>(i);
        }
    figures_.push_back(f);
    return static_cast<u16>(figures_.size() - 1);
}

void Figures::walk(Figure& f, Dir d) {
    f.path.clear();
    f.path.push_back(d);
    startStep(f);
}

void Figures::go(Figure& f, const std::vector<Dir>& path) {
    f.path.assign(path.begin(), path.end());
    if (!f.path.empty()) startStep(f);
}

std::optional<std::vector<Dir>> Figures::pathBetweenFlags(NodePos from, NodePos to) const {
    auto a = network_.flagAt(from);
    auto b = network_.flagAt(to);
    if (!a || !b) return std::nullopt;
    if (*a == *b) return std::vector<Dir>{};
    // Dijkstra over flags, road length in nodes.
    std::vector<int> dist(network_.flagCount(), 1 << 30);
    std::vector<u16> prevFlag(network_.flagCount(), kNone), prevRoad(network_.flagCount(), kNone);
    dist[*a] = 0;
    std::vector<bool> done(network_.flagCount(), false);
    for (;;) {
        u16 best = kNone;
        for (std::size_t i = 0; i < dist.size(); ++i)
            if (!done[i] && dist[i] < (1 << 30) && (best == kNone || dist[i] < dist[best])) best = static_cast<u16>(i);
        if (best == kNone || best == *b) break;
        done[best] = true;
        const Flag* fl = network_.flag(best);
        for (int d = 0; d < kDirections; ++d) {
            u16 n = fl->neighbourFlag[static_cast<std::size_t>(d)];
            u16 r = fl->road[static_cast<std::size_t>(d)];
            if (n == kNone || r == kNone) continue;
            int nd = dist[best] + static_cast<int>(network_.road(r)->nodes.size()) + 1;
            if (nd < dist[n]) dist[n] = nd, prevFlag[n] = best, prevRoad[n] = r;
        }
    }
    if (dist[*b] >= (1 << 30)) return std::nullopt;
    std::vector<u16> roads;
    for (u16 f = *b; f != *a; f = prevFlag[f]) roads.push_back(prevRoad[f]);
    std::vector<NodePos> nodes{from};
    u16 at = *a;
    for (auto it = roads.rbegin(); it != roads.rend(); ++it) {
        const Road* r = network_.road(*it);
        std::vector<NodePos> seg = r->nodes;
        bool forward = r->startFlag == at;
        if (!forward) std::reverse(seg.begin(), seg.end());
        nodes.insert(nodes.end(), seg.begin(), seg.end());
        at = forward ? r->endFlag : r->startFlag;
        nodes.push_back(network_.flag(at)->pos);
    }
    std::vector<Dir> steps;
    for (std::size_t i = 0; i + 1 < nodes.size(); ++i) {
        auto d = directionBetween(world_, nodes[i], nodes[i + 1]);
        if (!d) return std::nullopt;
        steps.push_back(*d);
    }
    return steps;
}

void Figures::startStep(Figure& f) {
    Dir d = f.path.front();
    f.path.pop_front();
    // A settler walking the roads (to work, to a site, home) uses each road
    // it sets off on from a flag: busy roads get a donkey (the game's rule).
    if (f.state == FigureState::GoingToWork || f.state == FigureState::GoingToSite || f.state == FigureState::GoingHome)
        if (auto fl = network_.flagAt(f.pos))
            if (const u16 r = network_.flag(*fl)->road[static_cast<std::size_t>(d)]; r != kNone) network_.countUse(r);
    NodePos next = world_.neighbour(f.pos, d);
    // Through a building's door, and a soldier's step to its opponent when
    // a fight starts, the game walks at a fixed speed of 14 (not by the
    // altitude, and without moving the shared speed rotation).
    auto isBuilding = [&](NodePos p) { return (world_.object(p) & 0xC000) == kObjectBuilding; };
    const bool door = (d == Dir::SouthEast && isBuilding(f.pos)) || (d == Dir::NorthWest && isBuilding(next));
    f.speed = door || f.state == FigureState::Fighting ? kFixedStepSpeed : speed_.next(world_.altitude(f.pos), world_.altitude(next));
    f.distance = 256 - f.speed;
    f.walkDir = d;
    f.pos = next;
}

std::vector<u16> Figures::step() {
    std::vector<u16> ready;
    walkedOnto_.clear();
    for (std::size_t i = 0; i < figures_.size(); ++i) {
        Figure& f = figures_[i];
        if (!f.used) continue;
        const bool walking = f.distance > 0;
        if (f.distance > 0) {
            f.distance = std::max(0, f.distance - f.speed);
            if (f.distance > 0) continue;
        }
        if (!f.path.empty()) {
            if (mayEnter_ && !mayEnter_(f, world_.neighbour(f.pos, f.path.front()))) continue;  // waits
            startStep(f);
            walkedOnto_.push_back(static_cast<u16>(i));
            continue;
        }
        if (walking) walkedOnto_.push_back(static_cast<u16>(i));
        f.walkDir.reset();
        ready.push_back(static_cast<u16>(i));
    }
    return ready;
}

}  // namespace s2
