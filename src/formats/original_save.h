// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"
#include "formats/map.h"

#include <array>
#include <vector>

namespace s2 {

// Saved games of the original game: a slot NNN is a set of files in the
// SAVE folder (WORLDNNN.DAT, TRANSNNN.DAT, CONTINNN.DAT, ...). Each file holds one object
// as the game's object stream writes it: a u16 class id, then the object's
// fields. See docs/formats/original_save.md.

// WORLDNNN.DAT: the map layers.
struct OriginalWorld {
    static constexpr u16 kClassId = 10001;
    static constexpr int kLayers = 15;

    enum Layer : int {
        Altitude = 0,
        TerrainUp = 1,
        TerrainDown = 2,
        Roads = 3,
        ObjectIndex = 4,
        ObjectType = 5,
        FigureLow = 6,   // first figure on the node, low byte (0xFFFF = none)
        FigureHigh = 7,  // ... high byte
        BuildQuality = 8,
        Owner = 9,       // bits 0-2 owner, 4-7 what the human players have seen
        Influence = 10,
        Resources = 11,
        Shading = 12,
        Scratch = 13,    // not saved
        Sea = 14,        // the sea or land region of the node
    };

    int width = 0;
    int height = 0;
    std::array<Bytes, kLayers> layers;

    u8 at(Layer l, int x, int y) const {
        return layers[static_cast<std::size_t>(l)][static_cast<std::size_t>(y * width + x)];
    }
};

OriginalWorld parseOriginalWorld(ByteSpan data);

// CNTRLNNN.DAT: a 578-byte block of the game's control state.
struct OriginalControl {
    static constexpr std::size_t kSize = 578;
    struct Player {
        bool active = false;
        int nation = 0;  // as in map files
        int kind = 0;    // 0 the human player, otherwise a computer player
        int leader = -1; // the computer player's leader (0..11)
    };
    u32 time = 0;       // the game clock
    int landscape = 0;  // 0 greenland, 1 wasteland, 2 winter
    std::array<Player, 8> players{};
};

OriginalControl parseOriginalControl(ByteSpan data);

// TRANSNNN.DAT: the economy, as tables of records. Unused records are left
// out; `index` is the record's number in its table (what other records refer
// to). 0xFFFF stands for "none" throughout.
struct OriginalTransport {
    static constexpr u16 kClassId = 11100;

    struct Flag {
        u16 index = 0;
        int x = 0, y = 0;
        int owner = 0;
        std::array<u16, 6> neighbour{};  // flag at the other end of each direction's road (E, SE, SW, W, NW, NE)
        std::array<u16, 6> road{};       // the road leaving in each direction
        u16 firstWare = 0xFFFF;          // the wares lying at the flag, chained
    };
    struct Road {
        u16 index = 0;
        u16 startFlag = 0, endFlag = 0;
        int type = 1;  // 1 normal, 2 donkey road, 0 water way
        int state = 5;    // +1: 1 waiting for its carrier, 5 served, 6 a donkey road
        int traffic = 0;  // +10: wares picked up (at 100 it becomes a donkey road)
        int b7 = 0, w8 = 0;  // fields not yet named
        std::vector<std::array<int, 2>> nodes;  // the nodes between the two flags
    };
    struct Building {
        u16 index = 0;
        int type = 0;
        u16 flag = 0;
        int owner = 0;
        u16 status = 0;  // bit 64 under construction, bit 256 finished, bit 2 door open
        std::array<u8, 28> raw{};
    };
    struct Store {
        u16 building = 0;
        std::array<u16, 31> wares{};
        std::array<u16, 30> people{};
    };
    struct Military {
        u16 index = 0;  // the record's own number
        u16 building = 0;
        int zone = 0, owner = 0, coming = 0, present = 0, capacity = 0;
        std::array<u8, 5> ranks{};
    };
    // One of the generic tables: the bytes of each used record.
    struct Table {
        u32 recordSize = 0;
        std::vector<std::pair<u16, Bytes>> records;
    };

    int width = 0, height = 0;
    std::vector<Flag> flags;
    std::vector<Road> roads;
    std::vector<Building> buildings;
    std::vector<Store> stores;
    std::vector<Military> military;
    u16 claimCounter = 0;
    Table wares, figures, requests;
    // A mission's events still to come (31-byte records, see
    // docs/formats/original_save.md) and the ones being watched (indices into
    // that table, 0xFF none).
    Table events;
    // Kept as they are, to be read where they are understood: the harbours
    // and expeditions (259-byte records), the sea routes (36), the fights in
    // progress (12) and the ships (170). Records of all zero bytes are left out.
    Table harbours, routes, fights, ships;
    std::array<u8, 40> activeEvents{};
    // Per player: the 1116-byte economy settings block, and the military
    // settings (7 bytes of the player block, the game's order).
    std::vector<Bytes> economy;
    std::array<std::array<u8, 7>, 8> militarySettings{};
    // The 10053-byte player blocks as they are (statistics, counters...).
    std::array<Bytes, 8> playerBlocks{};
};

OriginalTransport parseOriginalTransport(ByteSpan data);

// The files of one slot that the port reads.
// A letter in the post (MAILS): 28 bytes, see docs/formats/original_save.md.
struct OriginalLetter {
    int player = 0;
    int category = 0, kind = 0;
    u32 time = 0;            // the game clock when it came
    int x = -1, y = -1;      // where it is about (-1: nowhere)
    int buildingType = -1;
    u32 extra = 0;           // a geologist's find, a ship
};
std::vector<OriginalLetter> parseOriginalMails(ByteSpan mails);

// The computer players (COMPY), see docs/formats/original_save.md: per
// player in the game its job lists, its planners' state and its jobs.
struct OriginalComputer {
    bool present = false;
    std::vector<u16> roots, pending, active, kill;  // job slots
    u16 cursor = 0;                                 // the round-robin cursor
    std::array<Bytes, 22> planners{};               // each planner's saved fields (from its +6)
    struct Job {
        u16 slot = 0, type = 0;
        Bytes raw;  // the job's fields from +0 (+0..+21, then the type's own from +26)
    };
    std::vector<Job> jobs;
};
// Players in the game (CNTRL) say which blocks the file holds.
std::array<OriginalComputer, 8> parseOriginalComputers(ByteSpan compy, const OriginalControl& control);

struct OriginalSave {
    OriginalWorld world;
    OriginalControl control;
    OriginalTransport transport;
    std::vector<OriginalLetter> letters;
    std::array<OriginalComputer, 8> computers{};
};

OriginalSave parseOriginalSave(ByteSpan world, ByteSpan control, ByteSpan transport);

// A map description of the saved game (its layers, landscape and nations),
// for what is drawn from a map: the minimap, the landscape set.
MapFile mapFileOf(const OriginalSave& save);

// The run-length packing of saved layers: the first byte is the escape; the
// escape followed by a count of 4 or more and a value is that many values,
// followed by a smaller count it is the escape byte itself; any other byte
// stands for itself.
Bytes unpackSaveLayer(ByteSpan packed);

}  // namespace s2
