// SPDX-License-Identifier: GPL-3.0-or-later
#include "sim/settings.h"

namespace s2 {

namespace {

// Default weight of each building type for its inputs.
constexpr std::array<u8, 32> kBuildingWeight = {0,  0,  0,  0,  0,  70, 0,  30, 20, 50, 50, 60, 70, 40, 80, 100,
                                                20, 30, 100, 70, 50, 30, 10, 40, 10, 40, 50, 60, 70, 40, 10, 80};
constexpr std::array<u8, kToolTypes> kToolWeight = {10, 40, 20, 50, 70, 10, 30, 10, 20, 10, 20, 10};
constexpr std::array<u8, kTransportGroups> kTransportRank = {9, 7, 8, 11, 10, 2, 6, 5, 4, 3, 0, 12, 1, 13};
constexpr std::array<u8, 31> kWareGroup = {0, 1, 2, 3, 3, 3, 3, 3, 3, 4, 5, 6, 7, 8, 9, 10,
                                           11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 12, 13};

}  // namespace

const std::array<DistributionGroup, kDistributionGroups> kDistribution = {{
    {7, 4, {21, 20, 19, 18, 255}},               // food: the four mines
    {4, 4, {10, 7, 8, 17, 255}},                 // grain: mill, pig farm, donkey breeder, brewery
    {14, 2, {14, 13, 255, 255, 255}},            // iron: armory, metalworks
    {11, 3, {14, 12, 15, 255, 255}},             // coal: armory, iron smelter, mint
    {1, 3, {kConstruction, 13, 16, 255, 255}},   // boards: construction, metalworks, shipyard
    {9, 4, {11, 17, 8, 7, 255}},                 // water: bakery, brewery, donkey breeder, pig farm
}};

int wareGroup(int ware) { return ware >= 0 && ware < 31 ? kWareGroup[static_cast<std::size_t>(ware)] : 0; }

PlayerSettings PlayerSettings::defaults() {
    PlayerSettings s;
    s.construction.fill(100);
    for (std::size_t b = 0; b < s.weight.size(); ++b) s.weight[b].fill(kBuildingWeight[b]);
    for (std::size_t g = 0; g < kDistribution.size(); ++g) {
        const DistributionGroup& d = kDistribution[g];
        for (std::size_t k = 0; k < d.count; ++k) {
            u8 b = d.building[k];
            s.distribution[g][k] = b == kConstruction ? s.construction[d.ware] : s.weight[b][d.ware];
        }
    }
    s.tools = kToolWeight;
    s.transport = kTransportRank;
    s.military = {100, 50, 100, 50, 10, 30, 100};
    return s;
}

void PlayerSettings::setDistribution(int group, int slot, int value) {
    if (group < 0 || group >= kDistributionGroups) return;
    const DistributionGroup& d = kDistribution[static_cast<std::size_t>(group)];
    if (slot < 0 || slot >= d.count) return;
    const u8 v = static_cast<u8>(value < 0 ? 0 : value > 100 ? 100 : value);
    distribution[static_cast<std::size_t>(group)][static_cast<std::size_t>(slot)] = v;
    const u8 b = d.building[static_cast<std::size_t>(slot)];
    if (b == kConstruction) {
        construction[d.ware] = v;
    } else if (group == 0) {
        for (u8 w : kFoodWares) weight[b][w] = v;
    } else {
        weight[b][d.ware] = v;
    }
}

void PlayerSettings::setTransportRank(int group, int rank) {
    if (group < 0 || group >= kTransportGroups || rank < 0 || rank >= kTransportGroups) return;
    const u8 old = transport[static_cast<std::size_t>(group)];
    if (old == rank) return;
    for (u8& r : transport)
        if (r == rank) r = old;
    transport[static_cast<std::size_t>(group)] = static_cast<u8>(rank);
}

int PlayerSettings::transportGroupAt(int rank) const {
    for (std::size_t g = 0; g < transport.size(); ++g)
        if (transport[g] == rank) return static_cast<int>(g);
    return -1;
}

}  // namespace s2
