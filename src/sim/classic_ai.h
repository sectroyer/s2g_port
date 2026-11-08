// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/serialize.h"
#include "core/types.h"
#include "sim/world.h"

#include <array>
#include <vector>

namespace s2 {

class Game;

// The game's own computer player (see docs/classic_ai.md): planners that run
// every 40 steps (expansion, roads, storehouses, economy, attacks, stock,
// defence, military settings) and plan "jobs" (find a site, build a road,
// expand towards a node, run a building programme ...), which are carried
// out a little every 10 steps. All of it is plain data, saved with the game.

// One job. Which fields are used depends on the job type (see classic_ai.cpp).
struct ClassicJob {
    bool used = false;
    u8 type = 0;
    u8 flags = 0;  // 1 dispatched, 2 started, 4 in the round-robin list, 8 finished
    u16 parent = 0xFFFF, sibling = 0xFFFF, child = 0xFFFF;
    s16 owner = -1;    // the part told about the result
    s16 handler = -1;  // the part that runs it
    std::array<s32, 16> f{};  // the type's fields
    template <typename A>
    void serialize(A& a) {
        io(a, used), io(a, type), io(a, flags), io(a, parent), io(a, sibling), io(a, child), io(a, owner), io(a, handler), io(a, f);
    }
};

// The planner's view of the map: cells of 8x8 nodes with what they hold,
// four cells refreshed every game step.
struct ClassicMapCell {
    u8 stones = 0;            // granite in piles (capped 250)
    u8 trees = 0;             // % of nodes with a tree
    u8 iron = 0, coal = 0, gold = 0, granite = 0;  // mountain resources / 2 (capped 250)
    u8 fish = 0;              // fish in the water
    u8 large = 0;             // % of nodes where a large building fits
    u8 buildable = 0;         // % of nodes on buildable land
    template <typename A>
    void serialize(A& a) {
        io(a, stones), io(a, trees), io(a, iron), io(a, coal), io(a, gold), io(a, granite), io(a, fish), io(a, large), io(a, buildable);
    }
};

struct ClassicMap {
    int w = 0, h = 0;  // in cells
    std::vector<ClassicMapCell> cells;
    int cursor = 0;
    const ClassicMapCell& at(int cx, int cy) const { return cells[static_cast<std::size_t>(cy * w + cx)]; }
    template <typename A>
    void serialize(A& a) {
        io(a, w), io(a, h), io(a, cells), io(a, cursor);
    }
};

// One computer player.
struct ClassicAi {
    bool active = false;
    bool restored = false;  // carried over from a game saved by the original, waiting to start
    int player = 0;
    int profile = 0;  // difficulty table 0..3
    std::vector<ClassicJob> jobs = std::vector<ClassicJob>(300);
    std::vector<u16> roots, pending, active_, kill;
    int rrCursor = 0;

    // The planners' state.
    struct Expansion { int counter = 0, warehouseA = 0, warehouseB = 0; } expansion;
    struct Roads { int counter = 0, flag = 0xFFFF; } roads;
    struct Storehouses { int counter = 0, cx = 0, cy = 0; } storehouses;
    struct Economy { int big = 0, cx = 0, cy = 0; } economy;
    struct Attacks { int counterA = 0, iter = 0xFFFF, counterB = 0, hqPlayer = 0; } attacks;
    struct Request {
        u8 cat = 0xFF;
        s16 x = -1, y = -1;
        template <typename A>
        void serialize(A& a) {
            io(a, cat), io(a, x), io(a, y);
        }
    };
    struct Stock {
        int counter = 0;
        std::array<int, 9> queued{}, timer{}, cooldown{};
        std::array<Request, 100> slots{};
        bool applied = false;
        int warehouse = 0;
    } stock;
    struct Defence { int counter = 0, cx = 0, cy = 0; } defence;
    struct MilitaryCycle { int mode = 0, countdown = 0, set = 0, repick = 0; } militaryCycle;

    template <typename A>
    void serialize(A& a) {
        io(a, active), io(a, player), io(a, profile), io(a, jobs), io(a, roots), io(a, pending), io(a, active_), io(a, kill), io(a, rrCursor);
        io(a, expansion.counter), io(a, expansion.warehouseA), io(a, expansion.warehouseB), io(a, roads.counter), io(a, roads.flag);
        io(a, storehouses.counter), io(a, storehouses.cx), io(a, storehouses.cy), io(a, economy.big), io(a, economy.cx), io(a, economy.cy);
        io(a, attacks.counterA), io(a, attacks.iter), io(a, attacks.counterB), io(a, attacks.hqPlayer);
        io(a, stock.counter), io(a, stock.queued), io(a, stock.timer), io(a, stock.cooldown), io(a, stock.slots), io(a, stock.applied), io(a, stock.warehouse);
        io(a, defence.counter), io(a, defence.cx), io(a, defence.cy), io(a, militaryCycle.mode), io(a, militaryCycle.countdown), io(a, militaryCycle.set), io(a, militaryCycle.repick);
    }
};

// The difficulty table each of the game's 12 leaders plays with.
constexpr std::array<int, 12> kLeaderDifficulty = {0, 2, 1, 0, 3, 1, 1, 0, 2, 3, 2, 0};
inline int leaderDifficulty(int leader) { return leader >= 0 && leader < 12 ? kLeaderDifficulty[static_cast<std::size_t>(leader)] : 0; }

// Run by the game: the map refresh every step, a player's AI when its turn comes.
void classicMapInit(ClassicMap& m, const World& w);
void classicMapStep(ClassicMap& m, const World& w);
void classicAiStart(Game& g, ClassicAi& ai, int player, int profile);
void classicAiTick(Game& g, ClassicAi& ai, std::uint64_t step);
// Every 480 steps for a computer player: tool weights from the tools missing.
void classicAdjustTools(Game& g, int player);

}  // namespace s2
