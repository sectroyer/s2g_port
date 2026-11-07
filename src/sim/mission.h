// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/serialize.h"
#include "core/types.h"

#include <array>
#include <vector>

namespace s2 {

// A mission event (the game's record): what has to happen, the texts to show
// when it does, and what follows. See docs/formats/rtx.md.
struct MissionEvent {
    enum Type : u8 {
        End = 0, PositionOccupied = 1, PositionExplored = 2, WareAmount = 3, HouseAmount = 4, LandSize = 5,
        PeopleAmount = 6, FoundGold = 9, FoundIron = 10, FoundCoal = 11, FoundGranite = 12, FoundWater = 13,
        Direct = 14, SetMapElement = 16, ContactToPlayer = 17
    };
    u8 id = 0xFF;
    u8 type = Direct;
    s16 textA = -1, textB = -1;         // story text (goal text follows it) and the goal's number
    bool final = false;                 // the mission is won when it happens
    u8 next = 0xFF;                     // event whose counter goes up when it happens
    std::array<u8, 4> follow{0xFF, 0xFF, 0xFF, 0xFF};  // end events: events that become active
    std::array<u8, 6> enable{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};  // building types allowed when it happens
    std::array<u16, 3> unlock{};        // final event: missions opened up
    int counter = 0;                    // end events: how many of their events happened
    int a = 0, b = 0, c = 0;            // the condition's values (position, type and amount, ...)
    template <typename A>
    void serialize(A& ar) {
        io(ar, id), io(ar, type), io(ar, textA), io(ar, textB), io(ar, final), io(ar, next), io(ar, follow), io(ar, enable);
        io(ar, unlock), io(ar, counter), io(ar, a), io(ar, b), io(ar, c);
    }
};

struct MissionState {
    bool active = false;
    int textFile = -1;                  // DATA/TXT/MISS_nnn
    std::vector<MissionEvent> events;
    std::array<u8, 40> current{};       // ids of the events being watched (0xFF: free)
    bool won = false;
    std::vector<u16> unlocked;          // missions opened up by winning
    int bobs = -1;                      // GLOBAL_SET_BOBS: the mission's sprite set MIS<n>BOBS.LST
    // GLOBAL_SET_HQ_BOBS: the headquarters drawn with the mission's pictures
    // (building, shadow, open door; 0 none) instead of the nation's.
    std::array<int, 3> hqBobs{-1, -1, -1};
    template <typename A>
    void serialize(A& ar) {
        io(ar, active), io(ar, textFile), io(ar, events), io(ar, current), io(ar, won), io(ar, unlocked);
        if (ar.version >= 22) io(ar, bobs), io(ar, hqBobs);
    }
};

// A message a mission event shows: story text `textA` of the mission's text
// file, followed by its goal (text textA + 1); `textB` numbers the goal.
struct MissionMessage {
    int textA = -1, textB = -1;
    bool final = false;  // the winning event's: Continue or End (the chapter)
};

}  // namespace s2
