#include "doctest/doctest.h"
#include "sim/game.h"

#include <cstring>

using namespace s2;

namespace {

MapFile flatMap(int w, int h) {
    MapFile m;
    m.width = w;
    m.height = h;
    for (auto& l : m.layers) l.assign(static_cast<std::size_t>(w * h), 0);
    for (auto& b : m.layers[MapFile::TerrainRsu]) b = 0x08;
    for (auto& b : m.layers[MapFile::TerrainUsd]) b = 0x08;
    for (auto& b : m.layers[MapFile::Altitude]) b = 10;
    return m;
}

void script(Game& g) {
    g.submit(cmd::PlaceFlag{0, {4, 8}}, 0);
    g.submit(cmd::BuildRoad{0, {4, 8}, {10, 8}}, 3);
    g.submit(cmd::BuildRoad{0, {10, 8}, {10, 14}}, 5);
    g.submit(cmd::RemoveRoad{0, {7, 8}}, 9);
}

}  // namespace

TEST_CASE("step clock: 8 steps per second from a 60 Hz clock") {
    StepClock c;
    CHECK(c.stepsFor(0) == 1);
    CHECK(c.stepsFor(7) == 0);   // 7 * 8 / 60 = 0
    CHECK(c.stepsFor(8) == 1);   // 8 * 8 / 60 = 1, remainder dropped
    CHECK(c.stepsFor(68) == 8);  // a full second later
    CHECK(c.stepsFor(68 + 600) == 8);  // clamped after a long pause
    int total = 0;
    StepClock d;
    d.stepsFor(0);
    for (std::uint64_t t = 1; t <= 600; ++t) total += d.stepsFor(t);  // 10 s, called every clock tick
    CHECK(total == 75);  // every 8th clock tick yields one step (remainder dropped): 600 / 8
}

TEST_CASE("game: commands execute at their tick") {
    Game g(flatMap(24, 24), 1234);
    script(g);
    g.tick();
    CHECK(g.network().flagAt({4, 8}));
    for (int i = 0; i < 4; ++i) g.tick();
    CHECK(g.network().flagAt({10, 8}));
    CHECK(g.world().roads({7, 8}) != 0);
    for (int i = 0; i < 10; ++i) g.tick();
    CHECK(g.world().roads({7, 8}) == 0);       // removed at tick 9
    CHECK(g.network().flagAt({10, 14}));       // second road still there
}

TEST_CASE("game: same seed and commands give the same state") {
    Game a(flatMap(24, 24), 42), b(flatMap(24, 24), 42), c(flatMap(24, 24), 43);
    script(a);
    script(b);
    script(c);
    for (int i = 0; i < 20; ++i) {
        a.tick(), b.tick(), c.tick();
        a.rng().next(), b.rng().next(), c.rng().next();
        CHECK(a.stateHash() == b.stateHash());
    }
    CHECK(a.stateHash() != c.stateHash());  // the seed is part of the state
}
