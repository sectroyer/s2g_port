// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sim/game.h"

namespace s2 {

// A simple computer player. It only looks at the game state and acts through
// the same commands a human player uses, so games stay deterministic.
// This is the port's own opponent, not the original game's.
class ComputerPlayer {
public:
    explicit ComputerPlayer(int player) : player_(player) {}

    // Call once per simulation step; it thinks every `kThinkPeriod` steps.
    void update(Game& game);

    static constexpr int kThinkPeriod = 64;
    static constexpr int kMaxSites = 2;          // construction sites at a time
    static constexpr int kAttackPeriod = 1500;   // steps between attacks
    static constexpr int kAttackSoldiers = 4;

    int player() const { return player_; }

private:
    void think(Game& game);
    bool build(Game& game, int type);
    void attack(Game& game);
    int score(const Game& game, NodePos p, int type) const;

    int player_;
    std::uint64_t lastAttack_ = 0;
};

}  // namespace s2
