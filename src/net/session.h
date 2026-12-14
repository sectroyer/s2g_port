// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/serialize.h"
#include "net/discovery.h"
#include "net/lockstep.h"
#include "net/transport.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace s2::net {

// A network game from setting up to playing: the host listens, announces the
// game and takes devices that join into the open slots of its setup; it
// keeps everyone's copy of the setup up to date and at the start sends each
// device the map, the seed and its slot. From then on the game's messages go
// to the lockstep engine. Devices whose game differs (the port's build or
// the rules read from the player's game files) are refused, since their
// games would part ways.

// What makes two devices play the same game.
struct Identity {
    std::string build;   // the port's version
    std::uint64_t rules = 0;  // the rules from the game files (S2.EXE tables, animations)
    bool operator==(const Identity&) const = default;
};

struct Slot {
    enum Kind : u8 { Out = 0, Computer = 1, Host = 2, Open = 3, Joined = 4 };
    u8 kind = Out;      // Open: waiting for someone to join; Joined: a device's player
    std::string name;   // the person's (Host, Joined)
    s8 leader = -1;     // 0..11, -1: the map's
    bool human() const { return kind == Host || kind == Joined; }
    template <typename A>
    void serialize(A& a) {
        io(a, kind), io(a, name), io(a, leader);
    }
};

struct Lobby {
    std::string map;        // the map's path at the host (for the record)
    std::string mapTitle;
    u8 mapPlayers = 0;      // the map's players (rows of the setup)
    bool saved = false;     // a saved game continued (mapTitle: its title and time)
    std::array<Slot, 7> slots{};
    u8 objective = 0, alliances = 0, startGoods = 2;
    bool exploration = true, randomStart = false;
    template <typename A>
    void serialize(A& a) {
        io(a, map), io(a, mapTitle), io(a, mapPlayers), io(a, saved), io(a, slots), io(a, objective), io(a, alliances), io(a, startGoods), io(a, exploration), io(a, randomStart);
    }
    std::array<bool, 7> humans() const {
        std::array<bool, 7> h{};
        for (std::size_t i = 0; i < 7; ++i) h[i] = slots[i].human();
        return h;
    }
};

struct StartInfo {
    Lobby lobby;
    Bytes mapFile;      // the map, as the host read it
    u32 seed = 1;       // the game's
    u32 shuffle = 0;    // the start positions' shuffle
    int me = 0;         // this device's player
    Bytes savedGame;    // a saved game to continue (empty: a new game on the map)
    std::uint64_t startTick = 0;  // the game's step at the start (a saved game's)
};

class Session {
public:
    enum class State { Connecting, Lobby, Started, Closed };

    // Hosting: listens on kDefaultPort (another free one if taken) and
    // announces the game as `name`. The host's own player is the slot of
    // kind Host in the lobby it publishes.
    static std::unique_ptr<Session> host(const std::string& name, const Identity& id, std::string* error);
    // Joining the game at `address`.
    static std::unique_ptr<Session> join(const std::string& address, u16 port, const std::string& name, const Identity& id);
    ~Session();

    bool isHost() const { return host_; }
    State state() const { return state_; }
    // Why the session closed (refused, the host left, ...).
    const std::string& error() const { return error_; }
    u16 port() const;

    // Network I/O; once a frame, before and after the game's steps.
    void poll();

    // The setup: the host changes it and publishes it to everyone.
    Lobby& lobby() { return lobby_; }
    void publish();
    // A joined device's slot (-1 before the host answered).
    int mySlot() const { return slot_; }
    // A joined device: its leader (the host sets it in the lobby).
    void chooseLeader(int leader);
    // The host: lets the device of a slot go (the slot is no longer for it).
    void kick(int slot);

    // The host starts the game: everyone (itself too) gets a StartInfo.
    void start(const Bytes& mapFile, u32 seed, u32 shuffle, const Bytes& savedGame = {}, std::uint64_t startTick = 0);
    std::optional<StartInfo> takeStart() { return std::exchange(start_, std::nullopt); }

    // While the game runs (after the start).
    Lockstep* lockstep() { return lockstep_.get(); }
    // Who joined and who left, for a message on the screen.
    struct Notice {
        bool joined;
        std::string name;
    };
    std::vector<Notice> takeNotices() { return std::exchange(notices_, {}); }
    // Leaves (a joined device) or ends (the host) the network game.
    void close();

private:
    Session() = default;
    void hostPoll();
    void clientPoll();
    void hostMessage(std::size_t pending, Bytes msg);
    void sendLobby();
    void beginLockstep(const StartInfo& s);

    bool host_ = false;
    State state_ = State::Connecting;
    std::string error_;
    std::string name_;
    Identity id_;
    Lobby lobby_;
    int slot_ = -1;
    std::optional<StartInfo> start_;
    std::unique_ptr<Lockstep> lockstep_;
    std::vector<Notice> notices_;

    // Host.
    std::unique_ptr<Listener> listener_;
    std::unique_ptr<Announcer> announcer_;
    std::vector<std::unique_ptr<Connection>> pending_;       // before their hello
    std::array<std::unique_ptr<Connection>, 7> players_{};   // by slot

    // Joined device.
    std::unique_ptr<Connection> toHost_;
};

}  // namespace s2::net
