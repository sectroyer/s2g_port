#include "sim/territory.h"

#include <algorithm>

namespace s2 {

namespace {

// Spreads from one node to its six neighbours (the game's per-node step).
void spreadFrom(World& w, NodePos p, int player) {
    if (w.owner(p) != player) return;
    int strength = w.influence(p) & 0x0F;
    if (strength < 2) return;
    for (int d = 0; d < kDirections; ++d) {
        NodePos n = w.neighbour(p, static_cast<Dir>(d));
        if (w.influence(n) & 0x80) continue;
        u8 owner = w.owner(n);
        int s = w.influence(n) & 0x0F;
        if (owner == kNoOwner || s < strength - 1) {
            w.setOwner(n, static_cast<u8>(player));
            w.setInfluence(n, static_cast<u8>((w.influence(n) & 0xF0) | (strength - 1)));
        }
    }
}

// Walks the ring at distance r around p (6 * r nodes), starting r steps NW.
template <typename F>
void forRing(const World& w, NodePos p, int r, F&& f) {
    NodePos c = p;
    for (int i = 0; i < r; ++i) c = w.neighbour(c, Dir::NorthWest);
    for (int d = 0; d < kDirections; ++d)
        for (int k = 0; k < r; ++k) {
            f(c);
            c = w.neighbour(c, static_cast<Dir>(d));
        }
}

// Border bits 4..6 of the influence layer: the edge to the E, SE, SW
// neighbour separates different owners.
void updateBorders(World& w) {
    const Dir dirs[3] = {Dir::East, Dir::SouthEast, Dir::SouthWest};
    for (int y = 0; y < w.height(); ++y)
        for (int x = 0; x < w.width(); ++x) {
            NodePos p{x, y};
            u8 bits = 0;
            u8 o = w.owner(p);
            for (int k = 0; k < 3; ++k) {
                u8 on = w.owner(w.neighbour(p, dirs[k]));
                if (o != kNoOwner && on != o) bits |= static_cast<u8>(0x10 << k);
            }
            w.setInfluence(p, static_cast<u8>((w.influence(p) & 0x8F) | bits));
        }
}

}  // namespace

void recomputeTerritory(World& w, std::vector<TerritorySource> sources) {
    for (int y = 0; y < w.height(); ++y)
        for (int x = 0; x < w.width(); ++x) {
            w.setOwner({x, y}, kNoOwner);
            w.setInfluence({x, y}, static_cast<u8>(w.influence({x, y}) & 0x80));
        }
    std::stable_sort(sources.begin(), sources.end(),
                     [](const TerritorySource& a, const TerritorySource& b) { return a.order < b.order; });
    for (const TerritorySource& s : sources) {
        NodePos c = w.wrap(s.pos.x, s.pos.y);
        w.setOwner(c, static_cast<u8>(s.player));
        w.setInfluence(c, static_cast<u8>((w.influence(c) & 0xF0) | std::min(s.radius, 15)));
        spreadFrom(w, c, s.player);
        for (int r = 1; r < s.radius; ++r) forRing(w, c, r, [&](NodePos n) { spreadFrom(w, n, s.player); });
    }
    updateBorders(w);
}

}  // namespace s2
