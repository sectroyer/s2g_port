// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sim/world.h"

#include <vector>

namespace s2 {

constexpr u8 kNoOwner = 7;

// A building that claims land: position, owner and territory radius.
struct TerritorySource {
    NodePos pos;
    int player;
    int radius;
    int order;  // sources are applied in increasing order, ties as listed (the game: the order buildings began to claim land)
};

// Recomputes the owner and influence layers from scratch: every node is
// cleared, then each source spreads ring by ring. A node holds the strength
// left (radius at the building, one less per step); land spreads from nodes of
// strength >= 2 into unowned or weaker neighbours. Border bits are updated
// afterwards. See docs/rules/territory.md.
void recomputeTerritory(World& w, std::vector<TerritorySource> sources);

// Recomputes only the border edge bits and border nodes from the owners.
void recomputeBorders(World& w);

}  // namespace s2
