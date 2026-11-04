// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/serialize.h"
#include "core/types.h"
#include "sim/world.h"

#include <array>
#include <vector>

namespace s2 {

// A request already looked for a harbour and found none (until a new one is built).
constexpr u16 kNoHarbour = 0xFFFE;

// A harbour's record (see docs/rules/ships.md): the wares and people its
// island waits for from overseas, how many of them it has sent for, the
// seas it touches and an expedition being prepared.
struct Harbour {
    bool used = false;
    u16 building = 0xFFFF;
    int player = 0;
    std::array<u16, 31> demandW{}, forwardedW{};
    std::array<u16, 30> demandP{}, forwardedP{};
    std::array<u8, 6> sea{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};  // per node around the building
    int age = 0;                    // waiting age: +1 every 100 steps (at most 250), 0 when served
    bool expedition = false;        // an expedition is being prepared
    int boards = 0, stones = 0;     // its materials collected
    bool builder = false;           // its builder is there
    template <typename A>
    void serialize(A& a) {
        io(a, used), io(a, building), io(a, player), io(a, demandW), io(a, forwardedW), io(a, demandP), io(a, forwardedP), io(a, sea);
        io(a, age), io(a, expedition), io(a, boards), io(a, stones), io(a, builder);
    }
};

struct Ship {
    enum class Mode : u8 { Trade, Expedition, MakeRoom };
    bool used = false;
    int player = 0;
    NodePos pos;            // node it is at (or sailing to)
    NodePos from;           // the node it left (while sailing an edge)
    int edgeLeft = 0;       // steps left of the current edge (16 per edge)
    int dir = 0;            // the way it faces
    bool sailing = false;   // following its route
    Mode mode = Mode::Trade;
    u16 harbour = 0xFFFF;   // trade: the harbour it is at or sails to
    NodePos target{-1, -1};  // expedition / make-room: where it sails
    std::vector<u8> route;  // directions still to sail
    std::array<u16, 31> wares{};
    std::array<u16, 30> people{};
    u8 sea = 0xFF;
    std::array<bool, 6> sectors{};  // expedition: a harbour site lies that way
    bool canFound = false;          // expedition: the land here is nobody's
    int number = 0;                 // the player's ship number
    int load() const {
        int n = 0;
        for (u16 w : wares) n += w;
        for (u16 p : people) n += p;
        return n;
    }
    template <typename A>
    void serialize(A& a) {
        io(a, used), io(a, player), io(a, pos), io(a, from), io(a, edgeLeft), io(a, dir), io(a, sailing), io(a, mode), io(a, harbour), io(a, target);
        io(a, route), io(a, wares), io(a, people), io(a, sea), io(a, sectors), io(a, canFound), io(a, number);
    }
};

}  // namespace s2
