#include "sim/figures.h"

#include <algorithm>

namespace s2 {

int WalkSpeed::next(int from, int to) {
    // Speed tables of the original (4 values each, rotated for variety).
    static constexpr int kUp[4] = {6, 7, 9, 10};
    static constexpr int kLevel[4] = {13, 14, 15, 16};
    static constexpr int kDown[4] = {21, 22, 23, 24};
    rotation_ = (rotation_ + 1) & 3;
    int diff = (to & 0x7F) - (from & 0x7F);
    if (diff > 1) return kUp[rotation_];
    if (diff < -1) return kDown[rotation_];
    return kLevel[rotation_];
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

std::optional<u16> Figures::sendCarrier(int player, NodePos from, u16 road) {
    auto path = pathToRoad(from, road);
    if (!path) return std::nullopt;
    Figure f;
    f.used = true;
    f.player = player;
    f.job = FigureJob::Carrier;
    f.state = FigureState::GoingToRoad;
    f.pos = world_.wrap(from.x, from.y);
    f.path.assign(path->begin(), path->end());
    f.road = road;
    figures_.push_back(f);
    return static_cast<u16>(figures_.size() - 1);
}

void Figures::startStep(Figure& f) {
    Dir d = f.path.front();
    f.path.pop_front();
    NodePos next = world_.neighbour(f.pos, d);
    f.speed = speed_.next(world_.altitude(f.pos), world_.altitude(next));
    f.distance = 256 - f.speed;
    f.walkDir = d;
    f.pos = next;
}

void Figures::step() {
    for (Figure& f : figures_) {
        if (!f.used) continue;
        if (f.distance > 0) {
            f.distance = std::max(0, f.distance - f.speed);
            continue;
        }
        if (!f.path.empty()) {
            startStep(f);
            continue;
        }
        f.walkDir.reset();
        if (f.state == FigureState::GoingToRoad) f.state = FigureState::OnRoad;
    }
}

}  // namespace s2
