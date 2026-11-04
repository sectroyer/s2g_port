// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/serialize.h"
#include "core/types.h"

#include <array>

namespace s2 {

// The game's statistics: what the statistics window draws. See
// docs/rules/statistics.md.
enum class Stat : u8 { Land, Buildings, Inhabitants, Merchandise, Military, Gold, Productivity, Kills };
constexpr int kStats = 8;
constexpr int kStatScales = 4;    // samples every 180, 720, 2880 and 11520 steps
constexpr int kStatSamples = 40;  // per scale, newest first
constexpr std::array<int, kStatScales> kStatPeriod = {180, 720, 2880, 11520};

struct StatSample {
    std::array<u16, 14> produced{};  // wares made, by transport group
    std::array<u32, kStats> value{};
    template <typename A>
    void serialize(A& a) {
        io(a, produced), io(a, value);
    }
};

struct PlayerStatistics {
    std::array<std::array<StatSample, kStatSamples>, kStatScales> history{};
    std::array<u16, kStatScales> samples{};  // samples taken so far (at most 40)
    std::array<u16, 31> producedSince{};  // wares made since the last sample
    u32 gold = 0;   // coins ever had (start stock and minted)
    u32 kills = 0;  // enemy soldiers defeated
    template <typename A>
    void serialize(A& a) {
        io(a, history), io(a, samples), io(a, producedSince), io(a, gold), io(a, kills);
    }
};

}  // namespace s2
