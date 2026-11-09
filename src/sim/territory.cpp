// SPDX-License-Identifier: GPL-3.0-or-later
#include "sim/territory.h"

#include <algorithm>

namespace s2 {

namespace {

// A step without wrapping round the map (odd rows shifted half a node to
// the right): land does not spread across the map's edges, as in the game
// (its cursor marks a step across an edge, and such nodes are skipped).
NodePos step(NodePos p, Dir d) {
    const bool odd = (p.y & 1) != 0;
    switch (d) {
        case Dir::East: return {p.x + 1, p.y};
        case Dir::West: return {p.x - 1, p.y};
        case Dir::SouthEast: return {p.x + (odd ? 1 : 0), p.y + 1};
        case Dir::SouthWest: return {p.x - (odd ? 0 : 1), p.y + 1};
        case Dir::NorthWest: return {p.x - (odd ? 0 : 1), p.y - 1};
        case Dir::NorthEast: return {p.x + (odd ? 1 : 0), p.y - 1};
    }
    return p;
}
bool inside(const World& w, NodePos p) { return p.x >= 0 && p.y >= 0 && p.x < w.width() && p.y < w.height(); }

// Spreads from one node to its six neighbours (the game's per-node step).
void spreadFrom(World& w, NodePos p, int player) {
    if (!inside(w, p) || w.owner(p) != player) return;
    int strength = w.influence(p) & 0x0F;
    if (strength < 2) return;
    for (int d = 0; d < kDirections; ++d) {
        NodePos n = step(p, static_cast<Dir>(d));
        if (!inside(w, n)) continue;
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
    for (int i = 0; i < r; ++i) c = step(c, Dir::NorthWest);
    for (int d = 0; d < kDirections; ++d)
        for (int k = 0; k < r; ++k) {
            if (inside(w, c)) f(c);
            c = step(c, static_cast<Dir>(d));
        }
}

constexpr u8 kBorderNodeBit = 0x80;  // in the downward terrain byte, see World::borderNode

// Border bits 4..6 of the influence layer, as the game computes them. For the
// node's downward triangle (N, E, SE) and upward triangle (N, SE, SW): when
// exactly two corners share an owner (not "nobody") and the third differs,
// the edge between the two equal corners lies on the territory's edge. An
// edge's bit is kept on its left / upper end: 0x10 edge to E, 0x20 edge to SE,
// 0x40 edge to SW. Both ends get the "border node" bit 0x80 in their downward
// terrain byte. The bits are only ever added here (cleared beforehand).
void markBorders(World& w, NodePos n) {
    NodePos e = w.neighbour(n, Dir::East);
    NodePos se = w.neighbour(n, Dir::SouthEast);
    NodePos sw = w.neighbour(n, Dir::SouthWest);
    u8 on = w.owner(n), oe = w.owner(e), ose = w.owner(se), osw = w.owner(sw);
    auto pairOf = [](u8 a, u8 b, u8 c) {
        // Index of the equal pair among (a,b), (a,c), (b,c) when exactly two match.
        if (a == b && a != kNoOwner && c != a) return 0;
        if (a == c && a != kNoOwner && b != a) return 1;
        if (b == c && b != kNoOwner && a != b) return 2;
        return -1;
    };
    auto mark = [&](NodePos p) { w.setTerrain(p, w.terrainUp(p), static_cast<u8>(w.terrainDown(p) | kBorderNodeBit)); };
    auto addBits = [&](NodePos p, u8 bits) { w.setInfluence(p, static_cast<u8>(w.influence(p) | bits)); };
    u8 bits = 0;
    switch (pairOf(on, oe, ose)) {  // downward triangle
        case 0: bits |= 0x10; break;
        case 1: bits |= 0x20; break;
        case 2: addBits(e, 0x40), mark(e), mark(se); break;
        default: break;
    }
    switch (pairOf(on, ose, osw)) {  // upward triangle
        case 0: bits |= 0x20; break;
        case 1: bits |= 0x40, mark(sw); break;
        case 2: addBits(sw, 0x10), mark(sw); break;
        default: break;
    }
    if (bits) addBits(n, bits), mark(n);
}

void updateBorders(World& w) {
    for (int y = 0; y < w.height(); ++y)
        for (int x = 0; x < w.width(); ++x) {
            NodePos p{x, y};
            w.setInfluence(p, static_cast<u8>(w.influence(p) & 0x8F));
            w.setTerrain(p, w.terrainUp(p), static_cast<u8>(w.terrainDown(p) & ~kBorderNodeBit));
        }
    for (int y = 0; y < w.height(); ++y)
        for (int x = 0; x < w.width(); ++x) markBorders(w, {x, y});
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

void recomputeBorders(World& w) { updateBorders(w); }

}  // namespace s2
