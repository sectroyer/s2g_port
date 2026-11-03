#pragma once

#include "core/serialize.h"
#include "core/types.h"

#include <array>

namespace s2 {

// One distribution slider group: a ware and the buildings that share it
// (kConstruction stands for construction sites). See docs/rules/economy.md.
struct DistributionGroup {
    u8 ware;
    u8 count;
    std::array<u8, 5> building;
};
constexpr u8 kConstruction = 254;
constexpr int kDistributionGroups = 6;
extern const std::array<DistributionGroup, kDistributionGroups> kDistribution;
// The food group's slider applies to fish, bread and meat.
constexpr std::array<u8, 3> kFoodWares = {6, 8, 7};

constexpr int kToolTypes = 12;  // wares 16..27
constexpr int kFirstTool = 16;
constexpr int kTransportGroups = 14;

// The transport group of each ware (the ware table's byte 4).
int wareGroup(int ware);

// A player's economy settings.
struct PlayerSettings {
    // How much a building type wants a ware (0..100).
    std::array<std::array<u8, 31>, 32> weight{};
    // The same for construction sites.
    std::array<u8, 31> construction{};
    // The distribution window's sliders, per group and building.
    std::array<std::array<u8, 5>, kDistributionGroups> distribution{};
    // Relative weights of the tools a metalworks makes.
    std::array<u8, kToolTypes> tools{};
    // The rank (0 first) of each transport group.
    std::array<u8, kTransportGroups> transport{};

    static PlayerSettings defaults();
    // Moves slider `slot` of `group` and applies it to the weights.
    void setDistribution(int group, int slot, int value);
    // Gives transport group `group` the rank `rank`; the group that had it
    // takes the old rank of `group`.
    void setTransportRank(int group, int rank);
    // The group at a rank.
    int transportGroupAt(int rank) const;

    template <typename A>
    void serialize(A& a) {
        io(a, weight), io(a, construction), io(a, distribution), io(a, tools), io(a, transport);
    }
};

}  // namespace s2
