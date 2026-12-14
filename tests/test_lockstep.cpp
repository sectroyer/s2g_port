// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest/doctest.h"
#include "net/lockstep.h"

#include <deque>
#include <map>
#include <memory>
#include <random>

using namespace s2;
using namespace s2::net;

namespace {

// A flat map with three headquarters (players 0, 1 and 2).
MapFile threePlayerMap() {
    MapFile m;
    m.width = m.height = 64;
    for (auto& l : m.layers) l.assign(64 * 64, 0);
    for (auto& b : m.layers[MapFile::TerrainRsu]) b = 0x08;
    for (auto& b : m.layers[MapFile::TerrainUsd]) b = 0x08;
    for (auto& b : m.layers[MapFile::Altitude]) b = 10;
    const int at[3][2] = {{12, 12}, {44, 14}, {28, 46}};
    for (int p = 0; p < 3; ++p) {
        const auto i = static_cast<std::size_t>(at[p][1] * 64 + at[p][0]);
        m.layers[MapFile::ObjectType][i] = 0x80;
        m.layers[MapFile::ObjectIndex][i] = static_cast<u8>(p);
    }
    return m;
}

// Devices joined by a simulated network: every message arrives after a
// random delay, in order per connection (as over TCP).
struct Net {
    struct Device {
        std::unique_ptr<Game> game;
        std::unique_ptr<Lockstep> ls;
        int pace = 3;  // steps tried per frame
        bool gone = false;
        std::vector<std::uint64_t> leftAt;  // steps at which a player left
    };
    struct Msg {
        int at, from, to;
        Bytes bytes;
    };
    std::vector<Device> dev;
    std::deque<Msg> wire;
    std::mt19937 rng{7};
    int now = 0;
    std::map<std::pair<int, int>, int> lastArrival;  // per sender and receiver, to keep the order

    explicit Net(int players, const MapFile& map) {
        std::array<bool, 7> humans{};
        for (int p = 0; p < players; ++p) humans[static_cast<std::size_t>(p)] = true;
        for (int p = 0; p < players; ++p) {
            Device d;
            d.game = std::make_unique<Game>(map, 5);
            LockstepConfig c;
            c.me = p, c.humans = humans, c.host = p == 0;
            d.ls = std::make_unique<Lockstep>(c);
            dev.push_back(std::move(d));
        }
        for (std::size_t i = 0; i < dev.size(); ++i) {
            Device* d = &dev[i];
            d->ls->onLeft = [d](int) { d->leftAt.push_back(d->game->currentTick()); };
        }
    }

    // One frame: deliver what arrived, run each device, send what it wrote.
    void frame(std::uint64_t until) {
        ++now;
        for (auto it = wire.begin(); it != wire.end();) {
            if (it->at <= now) {
                if (!dev[static_cast<std::size_t>(it->to)].gone) dev[static_cast<std::size_t>(it->to)].ls->receive(it->from, it->bytes);
                it = wire.erase(it);
            } else {
                ++it;
            }
        }
        for (std::size_t i = 0; i < dev.size(); ++i) {
            Device& d = dev[i];
            if (d.gone) continue;
            for (int s = 0; s < d.pace && d.game->currentTick() < until; ++s) {
                if (!d.ls->beginStep(*d.game)) break;
                d.game->tick();
            }
            for (auto& o : d.ls->takeOutgoing()) {
                const int to = o.to < 0 ? 0 : o.to;
                int& last = lastArrival[{static_cast<int>(i), to}];
                const int at = std::max(last, now + 1 + static_cast<int>(rng() % 4));
                last = at;
                wire.push_back({at, static_cast<int>(i), to, std::move(o.msg)});
            }
        }
    }

    // Every device near its headquarters puts down flags now and then.
    void play(int device) {
        Device& d = dev[static_cast<std::size_t>(device)];
        if (d.gone || rng() % 3 != 0) return;
        const auto& hq = d.game->headquarters()[static_cast<std::size_t>(device)];
        const int dx = static_cast<int>(rng() % 9) - 4, dy = static_cast<int>(rng() % 9) - 4;
        d.ls->submit(cmd::PlaceFlag{0, {hq.pos.x + dx, hq.pos.y + dy}});  // the player is set by the lockstep
    }

    void runTo(std::uint64_t until, bool commands = true) {
        for (int guard = 0; guard < 100000; ++guard) {
            bool done = true;
            for (std::size_t i = 0; i < dev.size(); ++i) {
                if (dev[i].gone) continue;
                if (commands && dev[i].game->currentTick() + 40 < until) play(static_cast<int>(i));
                if (dev[i].game->currentTick() < until) done = false;
            }
            if (done) return;
            frame(until);
        }
        FAIL("the devices did not reach step " << until);
    }

    std::size_t flags(int device) const { return dev[static_cast<std::size_t>(device)].game->network().flagCount(); }
};

}  // namespace

TEST_SUITE_BEGIN("game_tables");  // the game needs the tables

TEST_CASE("lockstep: messages read back as written") {
    BatchMsg b{17, {cmd::PlaceFlag{3, {4, 5}}, cmd::Attack{3, {9, 8}, 6, false}}, std::make_pair(16u, std::uint64_t{0x1122334455667788})};
    Bytes m = encode(b);
    CHECK(m[0] == static_cast<u8>(MsgType::Batch));
    TurnMsg t{20, {cmd::BuildRoad{1, {1, 2}, {3, 4}}}, {2, 5}, 3, 4};
    Bytes n = encode(t);
    CHECK(n[0] == static_cast<u8>(MsgType::Turn));
    // A device takes a turn from the host and carries it out at its step.
    LockstepConfig c;
    c.me = 1, c.humans = {true, true}, c.delay = 1, c.turnSteps = 1;
    Lockstep ls(c);
    TurnMsg one{1, {cmd::PlaceFlag{1, {41, 17}}}, {}, 1, 0};  // near player 1's headquarters
    ls.receive(-1, encode(one));
    MapFile m2 = threePlayerMap();
    Game g(m2, 1);
    CHECK(ls.beginStep(g));  // turn 0: empty
    g.tick();
    CHECK(ls.beginStep(g));  // turn 1: the flag
    const std::size_t before = g.network().flagCount();
    g.tick();
    CHECK(g.network().flagCount() == before + 1);
    CHECK_FALSE(ls.beginStep(g));  // turn 2 has not come
    CHECK(ls.waiting());
}

TEST_CASE("lockstep: three devices with delays and different speeds play the same game") {
    Net net(3, threePlayerMap());
    net.dev[1].pace = 1;  // a slow device
    net.dev[2].pace = 5;
    const std::size_t start = net.flags(0);
    net.runTo(1200);
    const auto h = net.dev[0].game->stateHash();
    CHECK(net.dev[1].game->stateHash() == h);
    CHECK(net.dev[2].game->stateHash() == h);
    CHECK(net.flags(0) > start + 6);  // the players' commands were carried out
    for (auto& d : net.dev) CHECK_FALSE(d.ls->desync());
}

TEST_CASE("lockstep: a player who leaves becomes a computer player at the same step everywhere") {
    Net net(3, threePlayerMap());
    net.runTo(300);
    net.dev[2].gone = true;
    net.dev[0].ls->dropPlayer(2);
    net.runTo(2000);
    REQUIRE(net.dev[0].leftAt.size() == 1);
    REQUIRE(net.dev[1].leftAt.size() == 1);
    CHECK(net.dev[0].leftAt[0] == net.dev[1].leftAt[0]);
    CHECK(net.dev[0].game->stateHash() == net.dev[1].game->stateHash());
}

TEST_CASE("lockstep: a device whose game differs is found") {
    Net net(2, threePlayerMap());
    net.runTo(100);
    // Something changes the game on one device only (as a bug would).
    const auto& hq = net.dev[1].game->headquarters()[1];
    net.dev[1].game->submit(cmd::PlaceFlag{1, {hq.pos.x + 3, hq.pos.y + 3}});
    for (int i = 0; i < 400; ++i) net.frame(2000);
    CHECK(net.dev[0].ls->desync());
    CHECK(net.dev[1].ls->desync());
    CHECK(net.dev[0].game->currentTick() < 2000);  // the game stopped
}

TEST_CASE("lockstep: the host pauses and resumes everyone at the same step") {
    Net net(3, threePlayerMap());
    net.runTo(200, false);
    net.dev[0].ls->pause();
    for (int i = 0; i < 300; ++i) net.frame(100000);
    const std::uint64_t t = net.dev[0].game->currentTick();
    CHECK(net.dev[0].ls->paused());
    for (auto& d : net.dev) CHECK(d.game->currentTick() == t);
    net.dev[0].ls->resume();
    net.runTo(t + 400);
    CHECK(net.dev[1].game->stateHash() == net.dev[0].game->stateHash());
    CHECK(net.dev[2].game->stateHash() == net.dev[0].game->stateHash());
    CHECK_FALSE(net.dev[2].ls->paused());
}

TEST_SUITE_END();
