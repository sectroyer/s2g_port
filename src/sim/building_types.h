// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/serialize.h"
#include "core/types.h"

#include <array>
#include <vector>

namespace s2 {

constexpr int kBuildingTypes = 32;
constexpr int kBuildingHeadquarters = 24;

// Building type record as the original game defines it (27 bytes). Only some
// fields are understood so far; the raw bytes are kept for the rest.
struct BuildingTypeInfo {
    std::array<u8, 27> raw;

    u8 category() const { return raw[0]; }            // 1 civil, 2 storage/HQ/harbour, 3 military
    int territoryRadius() const { return raw[18]; }    // 0 = claims no land
    int viewRadius() const { return raw[19]; }
    // Graphics id: the building's sprites are 250 + 5 * gfx in its nation archive
    // (+0 building, +1 shadow, +2 construction skeleton, +3 its shadow, +4 extra).
    int gfx() const { return raw[1]; }
    // Space it needs (byte 22): 1 small, 2 medium, 3 mine, 4 large.
    int size() const { return raw[22]; }
    // Amounts of the two construction materials (boards, stones).
    int material(int k) const { return raw[static_cast<std::size_t>(16 + k)]; }
    // Worker job (byte 3) and product ware (byte 4); 255 = none.
    int workerJob() const { return raw[3]; }
    int product() const { return raw[4]; }
    // Wait between work cycles, in units of 48 steps (byte 7).
    int cycleWait() const { return raw[7]; }
    // Input wares (bytes 8..11, 255 = none) and how many of each it stores (12..15).
    int input(int k) const { return raw[static_cast<std::size_t>(8 + k)]; }
    int inputCapacity(int k) const { return raw[static_cast<std::size_t>(12 + k)]; }
    // Number of output slots (byte 6).
    int outputSlots() const { return raw[6]; }
    bool military() const { return category() == 3; }
    // Soldiers a military building holds (byte 21).
    int soldierCapacity() const { return raw[21]; }
};

const BuildingTypeInfo& buildingType(int type);

// Buildings occupy the object layer as 0x4000 | id (class 0x40..0x7F).
constexpr u16 kObjectBuilding = 0x4000;

// Ware and job ids (their names are the game's NAMES.ENG strings 0.. and 120..).
constexpr int kWareTypes = 31;
constexpr int kJobTypes = 30;

// The picture of each job in the map archive (2300 + value).
inline int jobPicture(int job) {
    static constexpr int kPicture[kJobTypes] = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14,
                                                15, 16, 17, 18, 19, 20, 26, 21, 22, 23, 24, 25, 28, 27, 29};
    return 2300 + (job >= 0 && job < kJobTypes ? kPicture[job] : 0);
}

struct Inventory {
    std::array<int, kWareTypes> wares{};
    std::array<int, kJobTypes> people{};
    template <typename A>
    void serialize(A& a) {
        io(a, wares), io(a, people);
    }
};

// The soldiers' jobs: 22 the private, 23..26 the higher ranks.
constexpr int kFirstSoldierJob = 22;

struct Building {
    bool used = false;
    int type = 0;
    int player = 0;
    int pos[2] = {0, 0};  // node x, y
    u16 flag = 0xFFFF;
    bool finished = true;
    Inventory stock;      // storehouses and the headquarters
    // Construction sites: materials (boards, stones) ordered, arrived and built in.
    std::array<int, 2> ordered{};
    std::array<int, 2> delivered{};
    std::array<int, 2> builtIn{};  // materials built in
    int counter = 0;               // construction counter (1..9 after a material, 0xFF waiting)
    u16 builder = 0xFFFF;
    bool builderPresent = false;
    // Workers: the worker is on its way (requested), at home, or out working.
    bool workerRequested = false;
    bool workerHome = false;
    bool waiting = false;  // between work cycles
    int waitCount = 0;     // 48-step units waited
    bool exhausted = false;  // quarry/fisher found nothing in reach and stopped
    std::array<u8, 4> outputs{0xFF, 0xFF, 0xFF, 0xFF};  // output slots (ware, 0xFF = empty)
    std::array<int, 4> inputs{};         // input wares in store
    std::array<int, 4> inputsOrdered{};  // on their way
    bool alternate = false;              // armory: shield or sword next
    // Military buildings: soldiers inside by rank (jobs 22..26), on their way,
    // and whether the first one has arrived (it then claims land).
    std::array<int, 5> soldiers{};
    int soldiersComing = 0;
    int defendersOut = 0;  // soldiers outside fighting for it (still its own)
    int promotionCounter = 0;  // grows by the building's size every 48 steps; > 20: promote
    bool occupied = false;
    // A workshop's work animation (ROM_ANIM.DAT), while it plays.
    bool animating = false;
    u16 animIndex = 0, animBack = 0;
    // Productivity (0..100), updated every 960 steps from the work counted.
    int productivity = 0;
    // Military buildings: 0 inland, 1 centre, 2 border (from the nearest enemy).
    int zone = 0;
    int workCount = 0;
    // Harbours: their harbour record (0xFFFF none).
    u16 harbour = 0xFFFF;
    // Shipyards: building ships instead of boats, and the node of the ship
    // being built (-1 none).
    bool shipMode = false;
    int shipSite[2] = {-1, -1};
    // Production stopped by the player (a military building: no more coins).
    bool stopped = false;
    // Storehouses: per ware and job, kStoreNot (take no more in) and
    // kStoreOut (send it out to other storehouses); `takeOutTurn` alternates
    // wares and people.
    static constexpr u8 kStoreNot = 1, kStoreOut = 2;
    std::array<u8, kWareTypes> storeWares{};
    std::array<u8, kJobTypes> storePeople{};
    bool takeOutTurn = false;
    // The headquarters' reserve: soldiers of each rank kept back to defend it
    // (taken out of the stock, never sent away): how many are wanted (0..15)
    // and how many are held.
    static constexpr int kReserveMax = 15;
    std::array<u8, 5> reserveWanted{}, reserveHeld{};
    // Construction sites: the spot (0..5) the builder goes to next.
    u8 builderSpot = 5;
    // When it began to claim land (the game's counter: a headquarters when
    // placed, a military building at its first soldier); land is claimed in
    // this order, earliest first.
    u16 claimOrder = 0;
    // A military building's owner as the game's military record keeps it (it
    // follows a capture, like the flag; 0xFF: its player).
    u8 recordOwner = 0xFF;
    // A finished military building's number among the game's military
    // records (the lowest free one when it is finished; 0xFFFF none). The
    // computer players look at enemy buildings in this order.
    u16 militaryRecord = 0xFFFF;
    // The player who built it (the game's byte +3; a capture does not change
    // it). The computer players like to take back what they built.
    u8 builtBy = 0xFF;
    template <typename A>
    void serialize(A& a) {
        io(a, used), io(a, type), io(a, player), io(a, pos), io(a, flag), io(a, finished), io(a, stock), io(a, ordered), io(a, delivered);
        io(a, builtIn), io(a, counter), io(a, builder), io(a, builderPresent), io(a, workerRequested), io(a, workerHome), io(a, waiting);
        io(a, waitCount), io(a, exhausted), io(a, outputs), io(a, inputs), io(a, inputsOrdered), io(a, alternate), io(a, soldiers);
        io(a, soldiersComing), io(a, defendersOut), io(a, promotionCounter), io(a, occupied), io(a, animating), io(a, animIndex), io(a, animBack);
        io(a, productivity), io(a, workCount), io(a, zone);
        if (a.version >= 11) io(a, harbour), io(a, shipMode), io(a, shipSite);
        if (a.version >= 12) io(a, stopped);
        if (a.version >= 13) io(a, storeWares), io(a, storePeople), io(a, takeOutTurn);
        if (a.version >= 17) io(a, reserveWanted), io(a, reserveHeld);
        if (a.version >= 18) io(a, builderSpot);
        if (a.version >= 19) io(a, claimOrder);
        if (a.version >= 24) io(a, recordOwner);
        if (a.version >= 25) io(a, militaryRecord);
        if (a.version >= 27) io(a, builtBy);
    }
};

// Starting stock of a headquarters, before multiplying by the start-goods
// factor (2 at the normal setting): (kind 0 = ware / 1 = job, id, count).
struct StockEntry {
    u8 kind, id;
    u8 count;
};
const std::vector<StockEntry>& headquartersStartStock();

}  // namespace s2
