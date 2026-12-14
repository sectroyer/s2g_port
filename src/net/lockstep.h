// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"
#include "sim/game.h"

#include <array>
#include <cstdint>
#include <functional>
#include <utility>
#include <map>
#include <optional>
#include <vector>

namespace s2::net {

// Network play in lockstep: every device runs the whole game, only the
// players' commands travel. The game is cut into turns of a few steps; a
// command given during turn X is carried out at the start of turn X + delay,
// on every device at the same step, and no device starts a turn before it
// has every player's commands for it.
//
// The devices form a star around the host: each sends its commands to the
// host (a Batch per turn, also when empty), and the host sends everyone the
// complete turn (a Turn) once it has every player's batch. The host decides
// alone what a turn holds (also who left), so all devices carry out the
// same. Nothing here knows about sockets: messages go in and out as bytes,
// addressed by player.
//
// Every so many turns each device puts the state hash into its batch; the
// host compares them and announces a desync if they differ.

constexpr u32 kProtocolVersion = 1;

struct LockstepConfig {
    int me = 0;                          // the player played on this device
    std::array<bool, 7> humans{};        // players played by people (on any device)
    bool host = false;
    int turnSteps = 2;                   // game steps per turn (8 steps a second)
    int delay = 2;                       // turns from a command to its execution
    int hashEvery = 8;                   // turns between state hash checks
    std::uint64_t startTick = 0;         // the game step turn 0 starts at
};

// Messages (each one is a whole message: the transport keeps them apart).
enum class MsgType : u8 { Batch = 1, Turn = 2, Desync = 3, Resume = 4 };

struct BatchMsg {  // device -> host: the sender's commands for `turn`
    u32 turn = 0;
    std::vector<Command> commands;
    std::optional<std::pair<u32, std::uint64_t>> hash;  // (turn, state hash at its start)
};

struct TurnMsg {  // host -> devices: everything turn `turn` holds
    u32 turn = 0;
    std::vector<Command> commands;  // by player, each in the order given
    std::vector<u8> left;           // players who left: computer players from this turn on
    u8 speed = 1;                   // the game's speed from this turn on
    u32 pause = 0;                  // if not 0: the game stops before this turn (pause number)
};

Bytes encode(const BatchMsg& m);
Bytes encode(const TurnMsg& m);
Bytes encodeDesync(u32 turn);
Bytes encodeResume(u32 pause);

class Lockstep {
public:
    explicit Lockstep(const LockstepConfig& c);

    // A command of the local player (its player is set to `me`).
    void submit(Command c);

    // Before each game step: true when the step may run. At the start of a
    // turn this puts the turn's commands into the game, makes players who
    // left computer players (through onLeft), sends this device's batch and,
    // on the host, completes turns. False: waiting for others, paused or out
    // of step.
    bool beginStep(Game& game);

    // A message from the host (on a device) or from player `from` (on the host).
    void receive(int from, ByteSpan msg);

    // Messages to send: to a player (from the host) or to the host (-1).
    struct Out {
        int to;
        Bytes msg;
    };
    std::vector<Out> takeOutgoing() { return std::exchange(out_, {}); }

    // Host: a player's connection is gone; from the next turn completed on
    // their device's commands are no longer waited for and their player is
    // a computer player.
    void dropPlayer(int player);

    // Host: the game's speed and pausing, for everyone (from the next turn
    // completed; resuming at once).
    void setSpeed(int speed) { speedWanted_ = static_cast<u8>(speed); }
    void pause();
    void resume();

    int speed() const { return speed_; }
    bool paused() const { return pausedAt_ != 0; }
    // The turn the hashes differed at (the game must stop), if any.
    std::optional<u32> desync() const { return desync_; }
    // Players whose commands the next turn waits for (host), for a message.
    std::vector<int> waitingFor() const;
    bool waiting() const { return waiting_; }
    // Complete turns received and not yet started (more than the delay: this device is behind).
    int turnsReady() const { return static_cast<int>(turns_.size()); }
    // Called with a player who left, before the step their computer player starts.
    std::function<void(int)> onLeft;

    const LockstepConfig& config() const { return cfg_; }

private:
    void sendBatch(u32 turn, std::optional<std::pair<u32, std::uint64_t>> hash);
    void hostTakeBatch(int player, BatchMsg b);
    void hostComplete();
    void takeTurn(TurnMsg t);
    void hostCheckHashes();
    void broadcast(const Bytes& msg);

    LockstepConfig cfg_;
    std::vector<Command> local_;           // commands given since the last batch
    std::map<u32, TurnMsg> turns_;         // complete turns not yet started
    std::optional<std::uint64_t> sentFor_; // the last turn start a batch was sent at
    std::vector<Out> out_;
    std::optional<u32> desync_;
    int speed_ = 1;
    u8 speedWanted_ = 1;
    u32 pausedAt_ = 0;    // the pause in force (0: running)
    u32 resumed_ = 0;     // the last pause number resumed
    u32 pauseNumber_ = 0; // host: pauses so far
    bool pauseWanted_ = false;
    bool waiting_ = false;

    // Host only.
    std::array<bool, 7> active_{};                        // players still waited for
    std::map<u32, std::array<std::optional<BatchMsg>, 7>> batches_;
    std::vector<u8> leftPending_;                         // dropped, not yet announced
    u32 nextTurn_ = 0;                                    // the next turn to complete
    std::map<u32, std::array<std::optional<std::uint64_t>, 7>> hashes_;
};

}  // namespace s2::net
