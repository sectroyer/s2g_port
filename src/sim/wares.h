// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/serialize.h"
#include "core/types.h"

namespace s2 {

constexpr int kWareBoards = 1;
constexpr int kWareStones = 2;
constexpr int kJobHelper = 0;
constexpr int kJobBuilder = 19;
constexpr int kJobPrivate = 22, kJobGeneral = 26;  // the soldier ranks

// A ware on its way: lying at a flag or carried by a figure.
struct Ware {
    bool used = false;
    u8 type = 0;
    int player = 0;
    u16 flag = 0xFFFF;          // flag it lies at (0xFFFF while carried)
    u16 carrier = 0xFFFF;       // figure carrying or about to fetch it
    u16 destination = 0xFFFF;   // building it is going to
    u16 nextRoad = 0xFFFF;      // road it leaves its flag by (0xFFFF: no way yet)
    template <typename A>
    void serialize(A& a) {
        io(a, used), io(a, type), io(a, player), io(a, flag), io(a, carrier), io(a, destination), io(a, nextRoad);
    }
};

// Graphics of each ware (the game's ware table): the map archive sprite is
// 2200 + value, and the same value is the carried-item block in CARRIER.BOB.
inline int wareGraphic(int type) {
    static constexpr u8 kGraphic[31] = {22, 23, 24, 33, 27, 18, 19, 32, 20, 11, 0, 31, 30, 29, 17, 28,
                                        1,  3,  4,  5,  2,  6,  7,  8,  9,  12, 13, 14, 16, 21, 15};
    return type >= 0 && type < 31 ? kGraphic[type] : 0;
}

// Where the wares lying at a flag are drawn, relative to the flag, per slot.
constexpr int kFlagWareX[8] = {2, -2, 5, -5, 8, -8, 11, -11};
constexpr int kFlagWareY[8] = {5, 5, 4, 4, 3, 3, 0, 0};

}  // namespace s2
