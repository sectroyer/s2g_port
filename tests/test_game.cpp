// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest/doctest.h"
#include "sim/game.h"
#include "sim/road_plan.h"

#include <memory>
#include <cstring>

using namespace s2;

// These need the game's tables (imported from S2.EXE).
TEST_SUITE_BEGIN("game_tables");

constexpr int kNoOwnerForTest = 7;

namespace {

MapFile flatMap(int w, int h) {
    MapFile m;
    m.width = w;
    m.height = h;
    for (auto& l : m.layers) l.assign(static_cast<std::size_t>(w * h), 0);
    for (auto& b : m.layers[MapFile::TerrainRsu]) b = 0x08;
    for (auto& b : m.layers[MapFile::TerrainUsd]) b = 0x08;
    for (auto& b : m.layers[MapFile::Altitude]) b = 10;
    // headquarters marker of player 0 in the middle
    std::size_t hq = static_cast<std::size_t>((h / 2) * w + w / 2);
    m.layers[MapFile::ObjectType][hq] = 0x80;
    m.layers[MapFile::ObjectIndex][hq] = 0;
    return m;
}

void script(Game& g) {
    g.submit(cmd::PlaceFlag{0, {12, 14}}, 0);
    g.submit(cmd::BuildRoad{0, {12, 14}, {18, 14}}, 3);
    g.submit(cmd::BuildRoad{0, {18, 14}, {18, 10}}, 5);
    g.submit(cmd::RemoveRoad{0, {15, 14}}, 9);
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
    Game g(flatMap(32, 32), 1234);
    script(g);
    g.tick();
    CHECK(g.network().flagAt({12, 14}));
    for (int i = 0; i < 4; ++i) g.tick();
    CHECK(g.network().flagAt({18, 14}));
    CHECK(g.world().roads({15, 14}) != 0);
    for (int i = 0; i < 10; ++i) g.tick();
    CHECK(g.world().roads({15, 14}) == 0);     // removed at tick 9
    CHECK(g.network().flagAt({18, 10}));       // second road still there
}

TEST_CASE("game: same seed and commands give the same state") {
    Game a(flatMap(32, 32), 42), b(flatMap(32, 32), 42), c(flatMap(32, 32), 43);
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

TEST_CASE("game: headquarters claim land, commands need own land") {
    Game g(flatMap(40, 40), 7);
    CHECK(g.world().owner({20, 20}) == 0);
    CHECK(g.world().owner({2, 2}) == kNoOwnerForTest);
    REQUIRE(g.network().flagAt(g.world().neighbour({20, 20}, Dir::SouthEast)));
    g.submit(cmd::PlaceFlag{0, {2, 2}});   // outside: ignored
    g.submit(cmd::PlaceFlag{0, {16, 20}});  // inside: placed
    g.tick();
    CHECK_FALSE(g.network().flagAt({2, 2}));
    CHECK(g.network().flagAt({16, 20}));
}

TEST_CASE("game: HQ starting stock and construction sites") {
    Game g(flatMap(40, 40), 7);
    REQUIRE(g.buildings().size() == 1);
    const Building& hq = g.buildings()[0];
    CHECK(hq.type == kBuildingHeadquarters);
    CHECK(hq.stock.wares[1] == 44);   // boards
    CHECK(hq.stock.wares[2] == 68);   // stones
    CHECK(hq.stock.people[0] == 52);  // helpers
    // a woodcutter (type 0, small) on flat meadow inside the land
    NodePos site{16, 22};
    CHECK(g.buildingFits(site, 0));
    g.submit(cmd::PlaceBuilding{0, site, 0});
    g.tick();
    REQUIRE(g.buildings().size() == 2);
    CHECK_FALSE(g.buildings()[1].finished);
    CHECK((g.world().object(site) & 0xC000) == kObjectBuilding);
    CHECK(g.network().flagAt(g.world().neighbour(site, Dir::SouthEast)));
    // a mine needs mountain: refused on meadow
    CHECK_FALSE(g.buildingFits({24, 18}, 18));
}

TEST_CASE("figures: walking speeds and a carrier reaching its road") {
    WalkSpeed ws;
    CHECK(ws.next(10, 10) == 14);  // rotation starts at the second entry
    CHECK(ws.next(10, 13) == 9);   // uphill
    CHECK(ws.next(13, 10) == 24);  // downhill
    CHECK(ws.next(10, 11) == 13);  // +1 counts as level

    Game g(flatMap(40, 40), 7);
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    g.submit(cmd::BuildRoad{0, hqFlag, {hqFlag.x - 6, hqFlag.y}});
    g.tick();
    REQUIRE(g.figures().all().size() == 1);
    CHECK(g.buildings()[0].stock.people[0] == 51);  // one helper left the HQ
    // 3 steps to the road's middle on level ground: about 3 * 17 ticks
    int ticks = 0;
    while (g.figures().all()[0].state != FigureState::OnRoad && ticks < 200) g.tick(), ++ticks;
    CHECK(ticks >= 45);
    CHECK(ticks <= 60);
}

TEST_CASE("economy: a site connected by road gets its builder and materials") {
    Game g(flatMap(40, 40), 7);
    NodePos site{16, 22};
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    NodePos siteFlag = g.world().neighbour(site, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, site, 0});
    g.submit(cmd::BuildRoad{0, hqFlag, siteFlag}, 1);
    const int boards = g.buildings()[0].stock.wares[kWareBoards];
    const int builders = g.buildings()[0].stock.people[kJobBuilder];
    const BuildingTypeInfo& info = buildingType(0);
    REQUIRE(info.material(0) + info.material(1) > 0);

    bool sawWareAtFlag = false, sawCarried = false;
    int ticks = 0;
    while (ticks < 4000 && !(g.buildings().size() > 1 && g.buildings()[1].finished)) {
        g.tick(), ++ticks;
        for (const Ware& w : g.wares()) {
            if (!w.used) continue;
            if (w.flag != kNone) sawWareAtFlag = true;
            else sawCarried = true;
        }
    }
    REQUIRE(g.buildings().size() == 2);
    CHECK(g.buildings()[1].finished);
    CHECK(sawWareAtFlag);
    CHECK(sawCarried);
    CHECK(g.buildings()[0].stock.wares[kWareBoards] == boards - info.material(0));
    CHECK(g.buildings()[1].delivered[0] == info.material(0));
    CHECK(g.buildings()[1].delivered[1] == info.material(1));
    // the builder walks home again
    for (int i = 0; i < 400; ++i) g.tick();
    CHECK(g.buildings()[0].stock.people[kJobBuilder] == builders);
}

TEST_CASE("economy: a builder without a road home is lost and finds the storehouse off-road") {
    Game g(flatMap(40, 40), 7);
    NodePos site{16, 22};
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    NodePos siteFlag = g.world().neighbour(site, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, site, 0});
    g.submit(cmd::BuildRoad{0, hqFlag, siteFlag}, 1);
    const int builders = g.buildings()[0].stock.people[kJobBuilder];
    const BuildingTypeInfo& info = buildingType(0);
    int t = 0;
    for (; t < 4000; ++t) {
        g.tick();
        const Building& b = g.buildings()[1];
        if (b.delivered[0] == info.material(0) && b.delivered[1] == info.material(1)) break;
    }
    REQUIRE(t < 4000);
    // Cut the site off: the road is dug up.
    const Road* r = nullptr;
    for (u16 i = 0; i < g.network().roadCount() + 8 && !r; ++i) r = g.network().road(i);
    REQUIRE(r);
    REQUIRE(!r->nodes.empty());
    g.submit(cmd::RemoveRoad{0, r->nodes[r->nodes.size() / 2]});
    // (He is lost only until his first step finds the storehouse in reach.)
    bool sawLost = false;
    for (int i = 0; i < 3000 && g.buildings()[0].stock.people[kJobBuilder] != builders; ++i) {
        g.tick();
        for (const Figure& f : g.figures().all())
            sawLost |= f.used && f.job == FigureJob::Builder && (f.state == FigureState::Lost || f.state == FigureState::GoingToStore);
    }
    CHECK(g.buildings()[1].finished);
    CHECK(sawLost);
    CHECK(g.buildings()[0].stock.people[kJobBuilder] == builders);
}

TEST_CASE("economy: the worker of a demolished building comes out lost and goes to the storehouse") {
    Game g(flatMap(40, 40), 7);
    NodePos site{16, 22};
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, site, 0});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(site, Dir::SouthEast)}, 1);
    int t = 0;
    for (; t < 6000 && !(g.buildings().size() > 1 && g.buildings()[1].workerHome); ++t) g.tick();
    REQUIRE(t < 6000);
    const int cutters = g.buildings()[0].stock.people[1];
    g.submit(cmd::DestroyBuilding{0, site});
    bool sawLost = false;
    for (int i = 0; i < 3000 && g.buildings()[0].stock.people[1] == cutters; ++i) {
        g.tick();
        for (const Figure& f : g.figures().all())
            sawLost |= f.used && static_cast<int>(f.job) == 1 && (f.state == FigureState::Lost || f.state == FigureState::GoingToStore);
    }
    CHECK(sawLost);
    CHECK(g.buildings()[0].stock.people[1] == cutters + 1);
}

TEST_CASE("economy: a builder on a road that is dug up is lost and goes back") {
    Game g(flatMap(40, 40), 7);
    NodePos site{13, 20};
    REQUIRE(g.buildingFits(site, 0));
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, site, 0});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(site, Dir::SouthEast)}, 1);
    const int builders = g.buildings()[0].stock.people[kJobBuilder];
    // Until the builder is out on the road, between the flags.
    const Road* r = nullptr;
    int t = 0;
    for (; t < 2000; ++t) {
        g.tick();
        r = nullptr;
        for (u16 i = 0; i < 16 && !r; ++i) r = g.network().road(i);
        bool onRoad = false;
        for (const Figure& f : g.figures().all())
            if (f.used && f.job == FigureJob::Builder && r && std::find(r->nodes.begin(), r->nodes.end(), f.pos) != r->nodes.end()) onRoad = true;
        if (onRoad) break;
    }
    REQUIRE(t < 2000);
    g.submit(cmd::RemoveRoad{0, r->nodes[r->nodes.size() / 2]});
    g.tick();
    bool lost = false;
    for (const Figure& f : g.figures().all())
        lost |= f.used && f.job == FigureJob::Builder && (f.state == FigureState::Lost || f.state == FigureState::GoingToStore);
    CHECK(lost);
    for (int i = 0; i < 3000 && g.buildings()[0].stock.people[kJobBuilder] != builders; ++i) g.tick();
    CHECK(g.buildings()[0].stock.people[kJobBuilder] == builders);
}

TEST_CASE("economy: wares are relayed flag to flag over several roads") {
    Game g(flatMap(40, 40), 7);
    NodePos site{13, 20};
    REQUIRE(g.buildingFits(site, 0));
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    NodePos mid{hqFlag.x - 4, hqFlag.y};
    NodePos siteFlag = g.world().neighbour(site, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, site, 0});
    g.submit(cmd::BuildRoad{0, hqFlag, mid}, 1);
    g.submit(cmd::BuildRoad{0, mid, siteFlag}, 2);
    int ticks = 0;
    g.tick();
    REQUIRE(g.buildings().size() == 2);
    while (ticks < 6000 && !g.buildings()[1].finished) g.tick(), ++ticks;
    CHECK(g.buildings()[1].finished);
    CHECK(g.network().roadCount() == 2);
}

namespace {
u16 grownTree(int species) { return static_cast<u16>((0xC4 | (species >> 2)) << 8 | (species & 3) << 6 | 0x30); }
}  // namespace

TEST_CASE("production: a woodcutter fells trees and its wood reaches the headquarters") {
    MapFile m = flatMap(40, 40);
    // a few grown trees west of the site
    for (NodePos t : {NodePos{11, 22}, NodePos{12, 24}, NodePos{11, 26}}) {
        std::size_t i = static_cast<std::size_t>(t.y * 40 + t.x);
        u16 obj = grownTree(0);
        m.layers[MapFile::ObjectIndex][i] = static_cast<u8>(obj & 0xFF);
        m.layers[MapFile::ObjectType][i] = static_cast<u8>(obj >> 8);
    }
    Game g(m, 7);
    NodePos site{16, 22};
    REQUIRE(g.buildingFits(site, 0));
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, site, 0});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(site, Dir::SouthEast)}, 1);
    const int wood = g.buildings()[0].stock.wares[0];
    const int woodcutters = g.buildings()[0].stock.people[1];
    int trees = 3;
    int ticks = 0;
    while (ticks < 20000 && g.buildings()[0].stock.wares[0] < wood + 2) {
        g.tick(), ++ticks;
        trees = 0;
        for (NodePos t : {NodePos{11, 22}, NodePos{12, 24}, NodePos{11, 26}})
            if ((g.world().object(t) & 0xFC00) == 0xC400) ++trees;
    }
    CHECK(g.buildings()[1].finished);
    CHECK(g.buildings()[0].stock.people[1] == woodcutters - 1);
    CHECK(g.buildings()[0].stock.wares[0] == wood + 2);
    CHECK(trees <= 1);
    MESSAGE("two logs after " << ticks << " steps");
}

TEST_CASE("economy: wood goes from the woodcutter straight to a sawmill that wants it") {
    MapFile m = flatMap(40, 40);
    for (NodePos t : {NodePos{11, 22}, NodePos{12, 24}, NodePos{11, 26}}) {
        std::size_t i = static_cast<std::size_t>(t.y * 40 + t.x);
        u16 obj = grownTree(0);
        m.layers[MapFile::ObjectIndex][i] = static_cast<u8>(obj & 0xFF);
        m.layers[MapFile::ObjectType][i] = static_cast<u8>(obj >> 8);
    }
    Game g(m, 7);
    NodePos cutter{16, 22}, mill{24, 22};
    REQUIRE(g.buildingFits(cutter, 0));
    REQUIRE(g.buildingFits(mill, 5));
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, cutter, 0});
    g.submit(cmd::PlaceBuilding{0, mill, 5});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(cutter, Dir::SouthEast)}, 1);
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(mill, Dir::SouthEast)}, 2);
    const u16 cutterId = 1, millId = 2;
    bool direct = false;
    int ticks = 0;
    for (; ticks < 30000 && !direct; ++ticks) {
        g.tick();
        for (const Ware& w : g.wares())
            if (w.used && w.type == 0 && w.destination == millId && w.flag == g.buildings()[cutterId].flag) direct = true;
    }
    CHECK(direct);
    MESSAGE("first log sent to the sawmill after " << ticks << " steps");
}

TEST_CASE("statistics: samples count land, buildings and the wares made") {
    MapFile m = flatMap(40, 40);
    for (NodePos t : {NodePos{11, 22}, NodePos{12, 24}, NodePos{11, 26}, NodePos{12, 20}}) {
        std::size_t i = static_cast<std::size_t>(t.y * 40 + t.x);
        u16 obj = grownTree(0);
        m.layers[MapFile::ObjectIndex][i] = static_cast<u8>(obj & 0xFF);
        m.layers[MapFile::ObjectType][i] = static_cast<u8>(obj >> 8);
    }
    Game g(m, 7);
    NodePos site{16, 22};
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, site, 0});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(site, Dir::SouthEast)}, 1);
    for (int t = 0; t < 6000; ++t) g.tick();
    const PlayerStatistics& st = g.statistics(0);
    const StatSample& last = st.history[0][0];
    CHECK(last.value[static_cast<std::size_t>(Stat::Land)] > 100);
    CHECK(last.value[static_cast<std::size_t>(Stat::Buildings)] == 2);
    CHECK(last.value[static_cast<std::size_t>(Stat::Inhabitants)] > 0);
    CHECK(last.value[static_cast<std::size_t>(Stat::Gold)] == static_cast<u32>(g.buildings()[0].stock.wares[15]));
    int wood = 0;
    for (const StatSample& s : st.history[0]) wood += s.produced[0];
    CHECK(wood >= 1);
    // The coarser scale adds up the finer one's latest four samples.
    CHECK(st.history[1][0].produced[0] <= wood);
    CHECK(g.buildings()[1].productivity > 0);
    MESSAGE(wood << " logs counted, woodcutter productivity " << g.buildings()[1].productivity);
}

TEST_CASE("production: a forester plants trees that grow") {
    Game g(flatMap(40, 40), 7);
    NodePos site{16, 22};
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, site, 1});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(site, Dir::SouthEast)}, 1);
    int planted = 0, grown = 0;
    for (int t = 0; t < 12000; ++t) g.tick();
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 40; ++x) {
            u16 o = g.world().object({x, y});
            if ((o & 0xFC00) != 0xC400) continue;
            ++planted;
            if (((o >> 4) & 3) == 3) ++grown;
        }
    CHECK(planted >= 3);
    CHECK(grown >= 1);
    MESSAGE(planted << " trees planted, " << grown << " grown");
}

TEST_CASE("production: a sawmill turns wood from the headquarters into boards") {
    Game g(flatMap(40, 40), 7);
    NodePos site{16, 22};
    REQUIRE(g.buildingFits(site, 5));
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, site, 5});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(site, Dir::SouthEast)}, 1);
    g.tick();
    const int wood = g.buildings()[0].stock.wares[0];
    int boardsLow = 1 << 30;
    int ticks = 0;
    // construction takes boards; afterwards boards must rise above the lowest level
    while (ticks < 20000) {
        g.tick(), ++ticks;
        boardsLow = std::min(boardsLow, g.buildings()[0].stock.wares[kWareBoards]);
        if (g.buildings()[1].finished && g.buildings()[0].stock.wares[kWareBoards] >= boardsLow + 2) break;
    }
    REQUIRE(g.buildings()[1].finished);
    CHECK(g.buildings()[0].stock.wares[kWareBoards] >= boardsLow + 2);
    CHECK(g.buildings()[0].stock.wares[0] < wood);  // wood went to the sawmill
    MESSAGE("two boards after " << ticks << " steps");
}

TEST_CASE("production: a stopped sawmill makes nothing until it is started again") {
    Game g(flatMap(40, 40), 7);
    NodePos site{16, 22};
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, site, 5});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(site, Dir::SouthEast)}, 1);
    g.tick();
    REQUIRE(g.buildings().size() == 2);
    for (int t = 0; t < 20000 && !(g.buildings()[1].finished && g.buildings()[1].workerHome); ++t) g.tick();
    REQUIRE(g.buildings()[1].workerHome);
    g.submit(cmd::SetProduction{0, site, true});
    for (int t = 0; t < 600; ++t) g.tick();  // a cycle under way ends
    const int boards = g.buildings()[0].stock.wares[kWareBoards];
    for (int t = 0; t < 3000; ++t) g.tick();
    CHECK(g.buildings()[1].stopped);
    CHECK(g.buildings()[0].stock.wares[kWareBoards] == boards);
    g.submit(cmd::SetProduction{0, site, false});
    for (int t = 0; t < 3000; ++t) g.tick();
    CHECK(g.buildings()[0].stock.wares[kWareBoards] > boards);
}

TEST_CASE("economy: the emergency programme keeps the last boards for a woodcutter") {
    Game g(flatMap(40, 40), 7);
    g.buildingForTesting(0).stock.wares[kWareBoards] = 3;
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    NodePos farm{14, 22}, cutter{24, 24};
    REQUIRE(g.buildingFits(farm, 6));
    REQUIRE(g.buildingFits(cutter, 0));
    g.submit(cmd::PlaceBuilding{0, farm, 6});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(farm, Dir::SouthEast)}, 1);
    g.submit(cmd::PlaceBuilding{0, cutter, 0}, 2);
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(cutter, Dir::SouthEast)}, 3);
    for (int t = 0; t < 4000; ++t) g.tick();
    REQUIRE(g.buildings().size() == 3);
    CHECK(g.emergency(0));
    const Building& f = g.buildings()[1];
    const Building& c = g.buildings()[2];
    CHECK(f.type == 6);
    CHECK(f.delivered[0] == 0);  // the farm gets no boards
    CHECK(c.delivered[0] + c.builtIn[0] > 0);
}

TEST_CASE("economy: a ware on its way to a building that is pulled down is put down safely") {
    Game g(flatMap(40, 40), 7);
    NodePos site{16, 22};
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, site, 5});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(site, Dir::SouthEast)}, 1);
    g.tick();
    bool pulled = false;
    for (int t = 0; t < 20000 && !pulled; ++t) {
        g.tick();
        for (const Ware& w : g.wares())
            if (w.used && w.destination == 1 && w.carrier != 0xFFFF && g.buildings()[1].finished) {
                g.submit(cmd::DestroyBuilding{0, site});
                pulled = true;
                break;
            }
    }
    REQUIRE(pulled);
    for (int t = 0; t < 3000; ++t) g.tick();  // the carrier gets there and puts it down
    for (const Ware& w : g.wares())
        if (w.used) CHECK((w.destination == 0xFFFF || g.buildings()[w.destination].used));
}

TEST_CASE("military: a scout explores the unseen land around a flag and comes back") {
    Game g(flatMap(60, 60), 7);
    NodePos hqFlag = g.world().neighbour({30, 30}, Dir::SouthEast);
    auto seen = [&] {
        int n = 0;
        for (int y = 0; y < 60; ++y)
            for (int x = 0; x < 60; ++x) n += g.world().seen({x, y}, 0);
        return n;
    };
    const int before = seen();
    g.buildingForTesting(0).stock.people[27] = 1;
    g.submit(cmd::SendScout{0, hqFlag});
    bool out = false, back = false;
    for (int t = 0; t < 30000 && !back; ++t) {
        g.tick();
        bool any = false;
        for (const Figure& f : g.figures().all()) any |= f.used && f.job == static_cast<FigureJob>(27);
        out |= any;
        back = out && !any;
    }
    MESSAGE("seen nodes " << before << " -> " << seen());
    CHECK(out);
    CHECK(back);
    CHECK(seen() > before + 100);
    CHECK(g.buildings()[0].stock.people[27] == 1);
}

namespace {
// Runs a building of `type` at (16, 22) connected to the headquarters and
// returns the steps until the headquarters holds `count` more of `ware`.
int runProducer(MapFile m, int type, int ware, int count, int maxTicks, Game** out = nullptr) {
    static std::unique_ptr<Game> keep;
    keep = std::make_unique<Game>(m, 7);
    Game& g = *keep;
    if (out) *out = &g;
    NodePos site{16, 22};
    if (!g.buildingFits(site, type)) return -2;
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, site, type});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(site, Dir::SouthEast)}, 1);
    g.tick();
    const int start = g.buildings()[0].stock.wares[static_cast<std::size_t>(ware)];
    for (int t = 1; t < maxTicks; ++t) {
        g.tick();
        if (g.buildings()[0].stock.wares[static_cast<std::size_t>(ware)] >= start + count) return t;
    }
    return -1;
}
void setObject(MapFile& m, NodePos p, u16 obj) {
    std::size_t i = static_cast<std::size_t>(p.y * m.width + p.x);
    m.layers[MapFile::ObjectIndex][i] = static_cast<u8>(obj & 0xFF);
    m.layers[MapFile::ObjectType][i] = static_cast<u8>(obj >> 8);
}
}  // namespace

TEST_CASE("production: a quarry cuts stone until the rock is gone") {
    MapFile m = flatMap(40, 40);
    setObject(m, {12, 22}, 0xCC02);  // granite, size 2
    Game* g = nullptr;
    int t = runProducer(m, 2, kWareStones, 2, 20000, &g);
    CHECK(t > 0);
    CHECK(g->world().object({12, 22}) == 0);
    MESSAGE("two stones after " << t << " steps");
}

TEST_CASE("production: a fisher catches fish from the water") {
    MapFile m = flatMap(40, 40);
    // a lake west of the site with fish
    for (int y = 18; y <= 28; ++y)
        for (int x = 4; x <= 11; ++x) {
            std::size_t i = static_cast<std::size_t>(y * 40 + x);
            m.layers[MapFile::TerrainRsu][i] = 0x05;
            m.layers[MapFile::TerrainUsd][i] = 0x05;
            m.layers[MapFile::Resources][i] = 0x87;
        }
    Game* g = nullptr;
    int t = runProducer(m, 3, 6, 2, 20000, &g);
    CHECK(t > 0);
    MESSAGE("two fish after " << t << " steps");
}

TEST_CASE("production: a farm sows fields, they ripen and are harvested") {
    Game* g = nullptr;
    int t = runProducer(flatMap(40, 40), 6, 4, 1, 40000, &g);
    CHECK(t > 0);
    MESSAGE("first grain after " << t << " steps");
}

TEST_CASE("production: a mine needs food and uses up the mountain's resource") {
    MapFile m = flatMap(40, 40);
    // mountain terrain with coal around the mine site
    for (int y = 19; y <= 25; ++y)
        for (int x = 13; x <= 19; ++x) {
            std::size_t i = static_cast<std::size_t>(y * 40 + x);
            m.layers[MapFile::TerrainRsu][i] = 0x01;
            m.layers[MapFile::TerrainUsd][i] = 0x01;
            m.layers[MapFile::Resources][i] = 0x41;  // coal, amount 1
        }
    Game* g = nullptr;
    int t = runProducer(m, 20, 11, 2, 20000, &g);
    CHECK(t > 0);
    MESSAGE("two coal after " << t << " steps");
}

TEST_CASE("production: a well draws water") {
    MapFile m = flatMap(40, 40);
    for (auto& r : m.layers[MapFile::Resources]) r = 0x21;
    Game* g = nullptr;
    int t = runProducer(m, 30, 9, 2, 20000, &g);
    CHECK(t > 0);
    MESSAGE("two water after " << t << " steps");
}

TEST_CASE("production: farm and well supply a donkey breeder") {
    MapFile m = flatMap(48, 48);
    for (auto& r : m.layers[MapFile::Resources]) r = 0x21;  // ground water everywhere
    Game g(m, 7);
    NodePos hq{24, 24};
    NodePos hqFlag = g.world().neighbour(hq, Dir::SouthEast);
    struct Site { NodePos pos; int type; };
    std::vector<Site> sites{{{18, 26}, 6}, {{30, 26}, 30}, {{24, 30}, 8}};
    for (const Site& s : sites) {
        REQUIRE(g.buildingFits(s.pos, s.type));
        g.submit(cmd::PlaceBuilding{0, s.pos, s.type});
    }
    g.tick();
    for (const Site& s : sites) g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(s.pos, Dir::SouthEast)});
    g.tick();
    REQUIRE(g.network().roadCount() == 3);
    const int donkeys = g.buildings()[0].stock.people[29];
    int t = 0;
    for (; t < 30000 && g.buildings()[0].stock.people[29] == donkeys; ++t) g.tick();
    CHECK(g.buildings()[0].stock.people[29] > donkeys);
    MESSAGE("first donkey after " << t << " steps");
}

TEST_CASE("production: a hunter shoots an animal, butchers it and brings meat") {
    MapFile m = flatMap(40, 40);
    m.layers[MapFile::Animals][static_cast<std::size_t>(28 * 40 + 14)] = 3;  // a roe deer south-west of the site
    Game* g = nullptr;
    int t = runProducer(m, 4, 7, 1, 20000, &g);
    CHECK(t > 0);
    int animals = 0;
    for (const Figure& f : g->figures().all()) animals += f.used && f.job == FigureJob::Animal;
    CHECK(animals == 0);  // the only one was taken (the flat map has no trees, so none spawn)
    MESSAGE("meat after " << t << " steps");
}

TEST_CASE("animals: a dense forest gets new animals") {
    MapFile m = flatMap(40, 40);
    for (int y = 0; y < 16; ++y)
        for (int x = 16; x < 32; ++x)
            if ((x + y) % 3 != 0) setObject(m, {x, y}, grownTree(0));  // about 170 trees in one block
    Game g(m, 5);
    int animals = 0;
    for (int t = 0; t < 2100 && animals == 0; ++t) {
        g.tick();
        animals = 0;
        for (const Figure& f : g.figures().all()) animals += f.used && f.job == FigureJob::Animal;
    }
    CHECK(animals == 1);
}

TEST_CASE("roads: clicking a flag further away builds the road straight to it") {
    Game g(flatMap(40, 40), 7);
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    NodePos far{hqFlag.x - 6, hqFlag.y};
    g.submit(cmd::PlaceFlag{0, far});
    g.tick();
    REQUIRE(g.network().flagAt(far).has_value());
    RoadPlan plan(g.world(), g.network(), 0, hqFlag);
    CHECK(plan.extendTo(far));  // one click on the far flag
    CHECK(plan.endsOnFlag());
    g.submit(cmd::BuildRoad{0, plan.start(), plan.end(), plan.type(), plan.steps()});
    g.tick();
    CHECK(g.network().roadCount() == 1);
}

TEST_CASE("roads: a click on a flag 2 or 3 nodes away builds the short road") {
    for (int d : {2, 3}) {
        Game g(flatMap(40, 40), 7);
        NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
        NodePos far{hqFlag.x - d, hqFlag.y};
        g.submit(cmd::PlaceFlag{0, far});
        g.tick();
        REQUIRE(g.network().flagAt(far).has_value());
        RoadPlan plan(g.world(), g.network(), 0, hqFlag);
        CHECK(plan.extendTo(far));
        CHECK(plan.endsOnFlag());
        CHECK(static_cast<int>(plan.steps().size()) == d);  // the shortest way
        g.submit(cmd::BuildRoad{0, plan.start(), plan.end(), plan.type(), plan.steps()});
        g.tick();
        CHECK(g.network().roadCount() == 1);
    }
}

TEST_CASE("roads: a flag on a road splits it, and a road may end on a road") {
    Game g(flatMap(40, 40), 7);
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    NodePos far{hqFlag.x - 6, hqFlag.y};
    g.submit(cmd::BuildRoad{0, hqFlag, far});
    for (int t = 0; t < 300; ++t) g.tick();  // its carrier arrives
    REQUIRE(g.network().roadCount() == 1);
    // A flag in the middle: two roads.
    NodePos mid{hqFlag.x - 2, hqFlag.y};
    g.submit(cmd::PlaceFlag{0, mid});
    g.tick();
    int roads = 0;
    for (std::size_t i = 0; i < g.network().roadCount(); ++i) roads += g.network().road(static_cast<u16>(i)) != nullptr;
    CHECK(roads == 2);
    const auto midFlag = g.network().flagAt(mid);
    REQUIRE(midFlag.has_value());
    int links = 0;
    for (u16 n : g.network().flag(*midFlag)->neighbourFlag) links += n != kNone;
    CHECK(links == 2);
    // Both parts get a carrier, and wares still reach the headquarters.
    for (int t = 0; t < 600; ++t) g.tick();
    int carriers = 0;
    for (const Figure& f : g.figures().all()) carriers += f.used && f.job == FigureJob::Carrier;
    CHECK(carriers == 2);
    // A new road ending on the middle of the western part (2 from both its flags).
    NodePos south{hqFlag.x - 4, hqFlag.y + 4};
    g.submit(cmd::PlaceFlag{0, south});
    g.tick();
    RoadPlan plan(g.world(), g.network(), 0, south);
    CHECK(plan.extendTo({hqFlag.x - 4, hqFlag.y}));  // a node of the road
    g.submit(cmd::BuildRoad{0, plan.start(), plan.end(), plan.type(), plan.steps()});
    g.tick();
    roads = 0;
    for (std::size_t i = 0; i < g.network().roadCount(); ++i) roads += g.network().road(static_cast<u16>(i)) != nullptr;
    CHECK(roads == 4);
}

TEST_CASE("economy: a road without a carrier gets one once a helper is there") {
    Game g(flatMap(40, 40), 7);
    g.buildingForTesting(0).stock.people[0] = 0;  // no helpers at all
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    g.submit(cmd::BuildRoad{0, hqFlag, {hqFlag.x - 6, hqFlag.y}});
    for (int t = 0; t < 50; ++t) g.tick();
    auto carriers = [&] {
        int n = 0;
        for (const Figure& f : g.figures().all()) n += f.used && f.job == FigureJob::Carrier;
        return n;
    };
    CHECK(carriers() == 0);
    g.buildingForTesting(0).stock.people[0] = 1;
    for (int t = 0; t < 40; ++t) g.tick();
    CHECK(carriers() == 1);
    CHECK(g.buildings()[0].stock.people[0] == 0);
}

TEST_CASE("economy: a busy road gets a donkey from the headquarters") {
    Game g(flatMap(40, 40), 7);
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    g.submit(cmd::BuildRoad{0, hqFlag, {hqFlag.x - 6, hqFlag.y}});
    g.tick();
    const int donkeys = g.buildings()[0].stock.people[29];
    for (int i = 0; i < 100; ++i) g.networkForTesting().countUse(0);
    CHECK(g.network().road(0)->type == RoadType::Donkey);
    for (int t = 0; t < 200; ++t) g.tick();
    CHECK(g.buildings()[0].stock.people[29] == donkeys - 1);
    int onRoad = 0;
    for (const Figure& f : g.figures().all()) onRoad += f.used && f.job == FigureJob::Donkey && f.state == FigureState::OnRoad;
    CHECK(onRoad == 1);
}

TEST_CASE("economy: products go to the nearest storehouse") {
    MapFile m = flatMap(40, 40);
    for (NodePos t : {NodePos{12, 24}, NodePos{12, 27}, NodePos{14, 28}}) setObject(m, t, grownTree(0));
    Game g(m, 7);
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    NodePos store{13, 20}, cutter{14, 24};
    REQUIRE(g.buildingFits(store, 22));
    g.submit(cmd::PlaceBuilding{0, store, 22});
    g.tick();
    REQUIRE(g.buildingFits(cutter, 0));
    REQUIRE(g.world().owner(cutter) == 0);
    g.submit(cmd::PlaceBuilding{0, cutter, 0});
    NodePos storeFlag = g.world().neighbour(store, Dir::SouthEast);
    g.submit(cmd::BuildRoad{0, hqFlag, storeFlag}, 2);
    g.submit(cmd::BuildRoad{0, storeFlag, g.world().neighbour(cutter, Dir::SouthEast)}, 3);
    int t = 0;
    for (; t < 20000 && g.buildings()[1].stock.wares[0] == 0; ++t) g.tick();
    REQUIRE(g.network().roadCount() == 2);
    CHECK(g.buildings()[1].finished);
    CHECK(g.buildings()[1].stock.wares[0] >= 1);  // the wood went into the storehouse
    MESSAGE("first wood in the storehouse after " << t << " steps");
}


TEST_CASE("economy: a storehouse sends out what it is set to, and takes no more in") {
    Game g(flatMap(40, 40), 7);
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    NodePos store{13, 20};
    g.submit(cmd::PlaceBuilding{0, store, 22});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(store, Dir::SouthEast)}, 1);
    g.tick();
    REQUIRE(g.buildings().size() == 2);
    int t = 0;
    for (; t < 20000 && !g.buildings()[1].finished; ++t) g.tick();
    REQUIRE(g.buildings()[1].finished);
    // The headquarters sends its stones and its foresters out.
    const int stones = g.buildings()[0].stock.wares[kWareStones];
    const int foresters = g.buildings()[0].stock.people[3];
    REQUIRE(stones > 0);
    REQUIRE(foresters > 0);
    g.submit(cmd::SetStorehouse{0, {20, 20}, false, kWareStones, Building::kStoreOut});
    g.submit(cmd::SetStorehouse{0, {20, 20}, true, 3, Building::kStoreOut});
    for (t = 0; t < 6000; ++t) g.tick();
    CHECK(g.buildings()[0].stock.wares[kWareStones] < stones);
    CHECK(g.buildings()[1].stock.wares[kWareStones] > 0);
    CHECK(g.buildings()[1].stock.people[3] > 0);
    CHECK(g.buildings()[0].stock.people[3] < foresters);
}

TEST_CASE("road plan: laid out in segments, undone, built along its steps") {
    Game g(flatMap(40, 40), 7);
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    RoadPlan plan(g.world(), g.network(), 0, hqFlag);
    CHECK(plan.empty());
    REQUIRE(plan.extendTo({hqFlag.x - 3, hqFlag.y}));
    const std::size_t first = plan.steps().size();
    REQUIRE(plan.extendTo({hqFlag.x - 5, hqFlag.y + 3}));
    CHECK(plan.steps().size() > first);
    CHECK_FALSE(plan.extendTo({hqFlag.x - 2, hqFlag.y}));  // would cross its own path
    CHECK(plan.undo());
    CHECK(plan.steps().size() == first);
    REQUIRE(plan.extendTo({hqFlag.x - 6, hqFlag.y + 2}));
    CHECK_FALSE(plan.extendTo({60, 60}));  // outside the player's land
    g.submit(cmd::BuildRoad{0, hqFlag, plan.end(), RoadType::Normal, plan.steps()});
    g.tick();
    REQUIRE(g.network().roadCount() == 1);
    const Road* r = g.network().road(0);
    CHECK(r->nodes.size() + 2 == plan.nodes().size());
    CHECK(g.network().flagAt(plan.end()));
    // a second plan can end on that flag, and is finished there
    RoadPlan back(g.world(), g.network(), 0, hqFlag);
    REQUIRE(back.extendTo({hqFlag.x - 3, hqFlag.y - 3}));
    REQUIRE(back.extendTo(plan.end()));
    CHECK(back.endsOnFlag());
    CHECK_FALSE(back.extendTo({hqFlag.x - 8, hqFlag.y}));
}

TEST_CASE("road plan: the node before the end takes one step back") {
    Game g(flatMap(40, 40), 7);
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    RoadPlan plan(g.world(), g.network(), 0, hqFlag);
    REQUIRE(plan.extendTo({hqFlag.x - 4, hqFlag.y}));
    const auto before = plan.nodes();
    REQUIRE(before.size() >= 3);
    // The red arrow's node: one step back, again and again, to the start.
    REQUIRE(plan.extendTo(before[before.size() - 2]));
    CHECK(plan.nodes().size() == before.size() - 1);
    CHECK(plan.end() == before[before.size() - 2]);
    while (!plan.empty()) REQUIRE(plan.extendTo(plan.nodes()[plan.nodes().size() - 2]));
    CHECK(plan.end() == hqFlag);
    CHECK_FALSE(plan.endsOnFlag());  // back at the start: nothing to build
    CHECK_FALSE(plan.undo());
    // and goes on from there as usual
    REQUIRE(plan.extendTo({hqFlag.x - 3, hqFlag.y}));
    CHECK(plan.undo());
    CHECK(plan.empty());
}

namespace {
// Full occupation everywhere, privates first.
void fullOccupation(Game& g, int player) {
    for (int k : {kOccupyInland, kOccupyCentre, kOccupyBorder}) g.submit(cmd::SetMilitary{player, k, 100});
    g.submit(cmd::SetMilitary{player, kDefenseStrength, 0});
}
}  // namespace

TEST_CASE("military: occupation follows the zone settings") {
    Game g(flatMap(60, 60), 7);
    NodePos hqFlag = g.world().neighbour({30, 30}, Dir::SouthEast);
    NodePos guard{37, 30};
    g.submit(cmd::PlaceBuilding{0, guard, 26});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(guard, Dir::SouthEast)}, 1);
    g.tick();
    g.submit(cmd::SetMilitary{0, kDefenseStrength, 0});  // weak soldiers: the privates come as reinforcements
    for (int t = 0; t < 8000 && !g.buildings()[1].occupied; ++t) g.tick();
    for (int t = 0; t < 2000; ++t) g.tick();
    // No enemy anywhere: inland, 10% of 3 soldiers, at least one.
    const Building& b = g.buildings()[1];
    CHECK(b.zone == 0);
    int inside = 0;
    for (int n : b.soldiers) inside += n;
    CHECK(inside == 1);
    // More occupation inland: the building fills up; less again: soldiers go home.
    g.submit(cmd::SetMilitary{0, kOccupyInland, 100});
    for (int t = 0; t < 3000; ++t) g.tick();
    inside = 0;
    for (int n : b.soldiers) inside += n;
    CHECK(inside == buildingType(26).soldierCapacity());
    g.submit(cmd::SetMilitary{0, kOccupyInland, 0});
    for (int t = 0; t < 3000; ++t) g.tick();
    inside = 0;
    for (int n : b.soldiers) inside += n;
    CHECK(inside == 1);
}

TEST_CASE("military: storehouses get helpers and recruit privates") {
    Game g(flatMap(60, 60), 7);
    Building& hq = g.buildingForTesting(0);
    hq.stock.wares[10] = 4, hq.stock.wares[28] = 3, hq.stock.wares[29] = 5;
    hq.stock.people[0] = 10;
    const int privates = hq.stock.people[22];
    g.submit(cmd::SetMilitary{0, kRecruits, 100});
    for (int t = 0; t < 240; ++t) g.tick();
    // Three of each (the fewest swords) become privates (one goes into the reserve); one new helper.
    CHECK(g.buildings()[0].stock.people[22] + g.buildings()[0].reserveHeld[0] == privates + 3);
    CHECK(g.buildings()[0].stock.wares[28] == 0);
    CHECK(g.buildings()[0].stock.wares[10] == 1);
    CHECK(g.buildings()[0].stock.people[0] == 10 - 3 + 1);
}

TEST_CASE("military: soldiers occupy a guardhouse and the land grows") {
    Game g(flatMap(60, 60), 7);
    fullOccupation(g, 0);
    g.submit(cmd::SetMilitary{0, kRecruits, 0});  // count only the soldiers sent out
    // HQ at (30, 30); a guardhouse near the eastern edge of its land
    NodePos hqFlag = g.world().neighbour({30, 30}, Dir::SouthEast);
    NodePos guard{37, 30};
    REQUIRE(g.world().owner(guard) == 0);
    REQUIRE(g.buildingFits(guard, 26));
    NodePos beyond{44, 30};
    REQUIRE(g.world().owner(beyond) == kNoOwnerForTest);
    g.submit(cmd::PlaceBuilding{0, guard, 26});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(guard, Dir::SouthEast)}, 1);
    const int privates = g.buildings()[0].stock.people[22];
    int t = 0;
    for (; t < 20000 && g.world().owner(beyond) != 0; ++t) g.tick();
    CHECK(g.world().owner(beyond) == 0);
    CHECK(g.buildings()[1].occupied);
    // The new land can be built on.
    int buildable = 0;
    for (int y = 25; y <= 35; ++y)
        for (int x = 42; x <= 46; ++x) buildable += (g.world().quality({x, y}) & 7) >= 2;
    MESSAGE("buildable nodes in the new land: " << buildable);
    CHECK(buildable > 10);
    for (int i = 0; i < 2000; ++i) g.tick();
    const int capacity = buildingType(26).soldierCapacity();
    CHECK(g.buildings()[1].soldiers[0] == capacity);
    CHECK(g.buildings()[0].stock.people[22] + g.buildings()[0].reserveHeld[0] == privates - capacity);
    MESSAGE("land grew after " << t << " steps; capacity " << capacity);
}

namespace {
MapFile twoPlayerMap(int eastX = 44) {
    MapFile m = flatMap(64, 40);
    // flatMap put player 0's headquarters in the middle; move it west, add player 1 east
    for (auto& v : m.layers[MapFile::ObjectType]) v = 0;
    for (auto& v : m.layers[MapFile::ObjectIndex]) v = 0;
    auto hq = [&](int x, int y, int player) {
        std::size_t i = static_cast<std::size_t>(y * 64 + x);
        m.layers[MapFile::ObjectType][i] = 0x80;
        m.layers[MapFile::ObjectIndex][i] = static_cast<u8>(player);
    };
    hq(16, 20, 0);
    hq(eastX, 20, 1);
    return m;
}
}  // namespace

TEST_CASE("military: an attack takes an enemy guardhouse") {
    Game g(twoPlayerMap(), 11);
    REQUIRE(g.buildings().size() == 2);
    // player 1 builds and mans a guardhouse towards player 0
    NodePos guard{36, 20};
    REQUIRE(g.world().owner(guard) == 1);
    REQUIRE(g.buildingFits(guard, 26));
    NodePos hq1Flag = g.world().neighbour({44, 20}, Dir::SouthEast);
    fullOccupation(g, 1);
    g.submit(cmd::PlaceBuilding{1, guard, 26});
    g.submit(cmd::BuildRoad{1, hq1Flag, g.world().neighbour(guard, Dir::SouthEast)}, 1);
    g.tick();
    REQUIRE(g.buildings().size() == 3);
    for (int t = 0; t < 8000 && g.buildings()[2].soldiers[0] < 3; ++t) g.tick();
    REQUIRE(g.buildings()[2].soldiers[0] == 3);
    // cut off from its headquarters, it gets no more soldiers
    const Road* road = g.network().road(0);
    REQUIRE(road);
    g.submit(cmd::RemoveRoad{1, road->nodes[road->nodes.size() / 2]});
    g.tick();
    REQUIRE(g.network().road(0) == nullptr);
    // player 0 mans a guardhouse of its own (with generals) and attacks from it
    NodePos guard0{0, 0};
    for (int x = 26; x > 18 && guard0.x == 0; --x)
        for (int y : {20, 22, 18})
            if (guard0.x == 0 && g.world().owner({x, y}) == 0 && g.buildingFits({x, y}, 26)) guard0 = {x, y};
    REQUIRE(guard0.x != 0);
    g.submit(cmd::PlaceBuilding{0, guard0, 26});
    g.submit(cmd::BuildRoad{0, g.world().neighbour({16, 20}, Dir::SouthEast), g.world().neighbour(guard0, Dir::SouthEast)}, g.currentTick() + 1);
    g.submit(cmd::SetMilitary{0, kAttackers, 100});
    for (int t = 0; t < 1; ++t) g.tick();
    const u16 own = static_cast<u16>(g.buildings().size() - 1);
    for (int t = 0; t < 8000 && !g.buildings()[own].occupied; ++t) g.tick();
    REQUIRE(g.buildings()[own].occupied);
    g.buildingForTesting(own).soldiers = {0, 0, 0, 0, 3};
    CHECK(g.attackersAvailable(0, guard) == 2);
    g.submit(cmd::Attack{0, guard, 10});
    g.tick();
    // The guardhouse keeps one: two generals go.
    CHECK(g.buildings()[own].soldiers[4] == 1);
    int t = 0;
    bool intercepted = false;  // the guardhouse (3 inside) sends one out to meet them
    bool fieldFight = false;   // they meet in the field, away from the flag
    const NodePos guardFlag = g.world().neighbour(guard, Dir::SouthEast);
    for (; t < 20000 && g.buildings()[2].player != 0; ++t) {
        g.tick();
        for (const Figure& x : g.figures().all()) {
            intercepted |= x.used && x.player == 1 && x.species == 2;
            if (x.used && x.state == FigureState::Fighting && x.hunter < g.figures().all().size()) {
                const Figure& o = g.figures().all()[x.hunter];
                fieldFight |= o.used && (o.species == 2 || x.species == 2) && !(x.pos == guardFlag) && o.pos == x.pos;
            }
        }
    }
    CHECK(intercepted);
    CHECK(fieldFight);
    CHECK(g.buildings()[2].player == 0);
    CHECK(g.buildings()[2].occupied);
    CHECK(g.world().owner(guard) == 0);
    MESSAGE("guardhouse taken after " << t << " steps");
    // its flag now belongs to player 0
    const Flag* f = g.network().flag(g.buildings()[2].flag);
    REQUIRE(f);
    CHECK(f->player == 0);
}

TEST_CASE("military: a catapult throws stones at an enemy guardhouse until it falls") {
    Game g(twoPlayerMap(40), 11);
    fullOccupation(g, 1);
    NodePos guard{33, 20};
    REQUIRE(g.buildingFits(guard, 26));
    g.submit(cmd::PlaceBuilding{1, guard, 26});
    g.submit(cmd::BuildRoad{1, g.world().neighbour({40, 20}, Dir::SouthEast), g.world().neighbour(guard, Dir::SouthEast)}, 1);
    g.tick();
    const u16 gid = static_cast<u16>(g.buildings().size() - 1);
    for (int t = 0; t < 8000 && g.buildings()[gid].soldiers[0] < 3; ++t) g.tick();
    REQUIRE(g.buildings()[gid].occupied);
    // Player 0's catapult within 12 of it, with a helper and stones.
    std::optional<u16> cat;
    for (int x = 27; x > 14 && !cat; --x)
        for (int y = 12; y <= 28 && !cat; ++y)
            if (!cat && g.world().owner({x, y}) == 0 && g.buildingFits({x, y}, 31) && g.world().distance({x, y}, guard) <= 12)
                cat = g.addBuildingForTesting(0, {x, y}, 31, true);
    REQUIRE(cat);
    Building& c = g.buildingForTesting(*cat);
    c.workerHome = true;
    c.inputs[0] = 4;
    int t = 0;
    for (; t < 30000 && g.buildings()[gid].used && g.buildings()[gid].player == 1; ++t) {
        g.tick();
        if (g.buildings()[*cat].inputs[0] == 0) g.buildingForTesting(*cat).inputs[0] = 4;
    }
    MESSAGE("guardhouse destroyed after " << t << " steps");
    CHECK(!(g.buildings()[gid].used && g.buildings()[gid].player == 1));
}

TEST_CASE("objective: the world campaign's, the last headquarters wins; allies do not attack each other") {
    Game g(twoPlayerMap(), 11);
    g.setObjective(Game::Objective::Headquarters);
    g.setTeam(0, 1), g.setTeam(1, 1);
    CHECK(g.friends(0, 1));
    g.buildingForTesting(0).soldiers = {};
    // An attack on an ally's headquarters is refused: nobody leaves.
    const std::size_t before = g.figures().all().size();
    g.submit(cmd::Attack{0, g.headquarters()[1].pos, 5});
    g.tick();
    int attackers = 0;
    for (const Figure& f : g.figures().all()) attackers += f.used && f.state == FigureState::Attacking;
    CHECK(attackers == 0);
    (void)before;
    for (int t = 0; t < 200; ++t) g.tick();
    CHECK_FALSE(g.over());
    g.setTeam(1, 0);
    g.buildingForTesting(1).type = 25;  // player 1 has no headquarters left
    for (int t = 0; t < 200; ++t) g.tick();
    CHECK(g.over());
    CHECK(g.winner() == 0);
}

TEST_CASE("objective: total domination wins, no buildings loses") {
    Game g(twoPlayerMap(), 11);
    g.setObjective(Game::Objective::Domination);
    for (int t = 0; t < 200; ++t) g.tick();
    CHECK_FALSE(g.over());
    g.buildingForTesting(1).used = false;  // player 1's last building gone
    for (int t = 0; t < 200; ++t) g.tick();
    CHECK(g.over());
    CHECK(g.winner() == 0);

    Game h(twoPlayerMap(), 11);
    h.buildingForTesting(0).used = false;
    for (int t = 0; t < 200; ++t) h.tick();
    CHECK(h.over());
    CHECK(h.winner() == -1);
}

TEST_CASE("military: blows follow the rank odds") {
    // private against private: hit chance per blow = 70/131 * (1 - 70/161)
    Rng rng(5);
    int hits = 0, n = 20000;
    for (int i = 0; i < n; ++i) {
        if (70 <= static_cast<int>(rng.below(131))) continue;
        if (70 > static_cast<int>(rng.below(161))) continue;
        ++hits;
    }
    double expected = 70.0 / 131.0 * (91.0 / 161.0);
    CHECK(std::abs(static_cast<double>(hits) / n - expected) < 0.02);
}

TEST_CASE("military: coins promote one soldier of every rank") {
    Game g(flatMap(60, 60), 7);
    fullOccupation(g, 0);
    NodePos hqFlag = g.world().neighbour({30, 30}, Dir::SouthEast);
    NodePos guard{37, 30};
    g.submit(cmd::PlaceBuilding{0, guard, 26});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(guard, Dir::SouthEast)}, 1);
    g.tick();
    REQUIRE(g.buildings().size() == 2);
    for (int t = 0; t < 8000 && g.buildings()[1].soldiers[0] < 3; ++t) g.tick();
    REQUIRE(g.buildings()[1].soldiers[0] == 3);
    g.buildingForTesting(1).inputs[0] = 2;  // two gold coins delivered
    // guardhouse size 1: the counter passes 20 after 21 rounds of 48 steps
    for (int t = 0; t < 1200; ++t) g.tick();
    const Building& b = g.buildings()[1];
    CHECK(b.soldiers[0] == 2);
    CHECK(b.soldiers[1] == 1);
    CHECK(b.inputs[0] == 1);
    for (int t = 0; t < 1200; ++t) g.tick();
    CHECK(b.soldiers[0] == 1);
    CHECK(b.soldiers[1] == 1);
    CHECK(b.soldiers[2] == 1);
    CHECK(b.inputs[0] == 0);
}

TEST_CASE("military: a destroyed headquarters burns, then leaves ashes") {
    Game g(twoPlayerMap(40), 11);
    // player 1's headquarters, all its soldiers sent away to attack nothing:
    // empty it directly, then attack it
    for (int r = 22; r <= 26; ++r) g.buildingForTesting(1).stock.people[static_cast<std::size_t>(r)] = 0;
    NodePos hq1{40, 20};
    g.submit(cmd::SetMilitary{1, kRecruits, 0});  // no new soldiers for the empty headquarters
    g.submit(cmd::SetMilitary{0, kDefenseStrength, 0});  // privates as reinforcements (the headquarters has no generals)
    // player 0 needs a soldier within reach: from its headquarters (24 nodes) it is too far,
    // so build a guardhouse halfway first
    NodePos guard{0, 0};
    for (int x = 26; x > 18 && guard.x == 0; --x)
        for (int y : {20, 22, 18})
            if (guard.x == 0 && g.world().owner({x, y}) == 0 && g.buildingFits({x, y}, 26)) guard = {x, y};
    REQUIRE(guard.x != 0);
    NodePos hq0Flag = g.world().neighbour({16, 20}, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, guard, 26});
    g.submit(cmd::BuildRoad{0, hq0Flag, g.world().neighbour(guard, Dir::SouthEast)}, 1);
    g.tick();
    REQUIRE(g.buildings().size() == 3);
    for (int t = 0; t < 8000 && !g.buildings()[2].occupied; ++t) g.tick();
    REQUIRE(g.buildings()[2].occupied);
    for (int t = 0; t < 2000; ++t) g.tick();
    g.submit(cmd::Attack{0, hq1, 3});
    int t = 0;
    for (; t < 6000 && g.buildings()[1].used; ++t) g.tick();
    REQUIRE_FALSE(g.buildings()[1].used);
    CHECK((g.world().object(hq1) & 0xFC00) == 0xDC00);  // fire
    for (int i = 0; i < 6 * 256; ++i) g.tick();
    CHECK((g.world().object(hq1) & 0xFC00) == 0xE000);  // ashes
    for (int i = 0; i < 3 * 256; ++i) g.tick();
    CHECK(g.world().object(hq1) == 0);
    MESSAGE("headquarters destroyed after " << t << " steps");
}

TEST_CASE("commands: demolish a building, remove a flag") {
    Game g(flatMap(40, 40), 7);
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    NodePos site{16, 22};
    NodePos siteFlag = g.world().neighbour(site, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, site, 0});
    g.submit(cmd::BuildRoad{0, hqFlag, siteFlag}, 1);
    g.tick(), g.tick();
    REQUIRE(g.buildings().size() == 2);
    REQUIRE(g.network().roadCount() == 1);
    g.submit(cmd::DestroyBuilding{1, site});  // not player 1's
    g.tick();
    CHECK(g.buildings()[1].used);
    g.submit(cmd::DestroyBuilding{0, site});
    g.tick();
    CHECK_FALSE(g.buildings()[1].used);
    CHECK((g.world().object(site) & 0xFC00) == 0xDC00);  // it burns
    g.submit(cmd::RemoveFlag{0, siteFlag});
    g.tick();
    CHECK_FALSE(g.network().flagAt(siteFlag));
    CHECK(g.network().road(0) == nullptr);  // its road went with it
    g.submit(cmd::DestroyBuilding{0, {20, 20}});  // the headquarters stays
    g.tick();
    CHECK(g.buildings()[0].used);
}

TEST_CASE("save game: the classic computer player goes on the same after loading") {
    MapFile m = flatMap(60, 60);
    for (NodePos t : {NodePos{24, 30}, NodePos{25, 33}, NodePos{36, 28}, NodePos{35, 33}}) setObject(m, t, grownTree(0));
    Game g(m, 5);
    g.startClassicAi(0, 0);
    for (int t = 0; t < 4000; ++t) g.tick();
    Bytes saved = g.save();
    Game h(flatMap(8, 8), 1);
    h.load(saved);
    CHECK(h.classicAi(0));
    for (int t = 0; t < 4000; ++t) g.tick(), h.tick();
    CHECK(h.stateHash() == g.stateHash());
    int built = 0;
    for (const Building& b : g.buildings()) built += b.used && b.player == 0 && b.type != kBuildingHeadquarters;
    CHECK(built > 0);
    MESSAGE("classic computer player: " << built << " buildings after 8000 steps");
}

TEST_CASE("save game: a loaded game is the same and goes on the same") {
    MapFile m = flatMap(40, 40);
    for (NodePos t : {NodePos{11, 22}, NodePos{12, 24}, NodePos{11, 26}}) setObject(m, t, grownTree(0));
    Game g(m, 9);
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    g.submit(cmd::PlaceBuilding{0, {16, 22}, 0});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour({16, 22}, Dir::SouthEast)}, 1);
    g.submit(cmd::PlaceBuilding{0, {24, 22}, 5});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour({24, 22}, Dir::SouthEast)}, 2);
    for (int t = 0; t < 2500; ++t) g.tick();
    g.submit(cmd::PlaceFlag{0, {20, 26}}, g.currentTick() + 5);  // still pending when saved
    Bytes saved = g.save();
    Game h(flatMap(8, 8), 1);  // any game: loading replaces everything
    h.load(saved);
    CHECK(h.stateHash() == g.stateHash());
    CHECK(h.currentTick() == g.currentTick());
    for (int t = 0; t < 3000; ++t) g.tick(), h.tick();
    CHECK(h.stateHash() == g.stateHash());
    CHECK(h.network().flagAt({20, 26}).has_value());
    // not a saved game
    Bytes junk(16, 0);
    CHECK_THROWS(h.load(junk));
    MESSAGE("saved game: " << saved.size() << " bytes");
}

TEST_CASE("fog of war: the headquarters and military buildings look around") {
    Game g(flatMap(60, 60), 7);
    CHECK(g.world().seen({30, 30}, 0));
    CHECK(g.world().seen({38, 30}, 0));      // within the headquarters' view radius
    CHECK_FALSE(g.world().seen({48, 30}, 0));
    CHECK(g.world().seen({48, 30}, 3));      // computer players see everything
    NodePos hqFlag = g.world().neighbour({30, 30}, Dir::SouthEast);
    NodePos guard{37, 30};
    g.submit(cmd::PlaceBuilding{0, guard, 26});
    g.submit(cmd::BuildRoad{0, hqFlag, g.world().neighbour(guard, Dir::SouthEast)}, 1);
    for (int t = 0; t < 8000 && !g.world().seen({48, 30}, 0); ++t) g.tick();
    CHECK(g.world().seen({48, 30}, 0));  // the guardhouse sees 12 nodes around it
}

TEST_CASE("geologist: examines the land around a flag and puts up signs") {
    MapFile m = flatMap(40, 40);
    // a mountain with coal west of the headquarters
    for (int y = 14; y <= 28; ++y)
        for (int x = 8; x <= 15; ++x) {
            std::size_t i = static_cast<std::size_t>(y * 40 + x);
            m.layers[MapFile::TerrainRsu][i] = 0x01;
            m.layers[MapFile::TerrainUsd][i] = 0x01;
            m.layers[MapFile::Resources][i] = 0x45;  // coal, amount 5
        }
    Game g(m, 2);
    NodePos hqFlag = g.world().neighbour({20, 20}, Dir::SouthEast);
    NodePos flag{hqFlag.x - 5, hqFlag.y};
    g.submit(cmd::BuildRoad{0, hqFlag, flag});
    g.tick();
    REQUIRE(g.network().flagAt(flag));
    const int geologists = g.buildings()[0].stock.people[21];
    g.submit(cmd::SendGeologist{0, flag});
    int t = 0;
    for (; t < 20000 && !g.found(0, 2); ++t) g.tick();
    CHECK(g.found(0, 2));  // coal
    CHECK_FALSE(g.found(0, 1));  // no gold here
    int coalSigns = 0;
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 40; ++x) {
            u16 o = g.world().object({x, y});
            if ((o & 0xFC00) == 0xD800 && ((o >> 7) & 7) == 2) ++coalSigns;
        }
    CHECK(coalSigns >= 1);
    // he comes home after his fifteen places
    for (int i = 0; i < 20000 && g.buildings()[0].stock.people[21] != geologists; ++i) g.tick();
    CHECK(g.buildings()[0].stock.people[21] == geologists);
    MESSAGE("coal found after " << t << " steps, " << coalSigns << " coal signs");
}

TEST_CASE("military: the headquarters keeps soldiers in reserve") {
    Game g(flatMap(40, 40), 7);
    const Building& hq = g.buildings()[0];
    const auto privates = [&] { return hq.stock.people[kFirstSoldierJob]; };
    const int before = privates();
    REQUIRE(before > 0);
    // One of each rank wanted at the start; the privates of the stock fill it.
    CHECK(hq.reserveWanted == std::array<u8, 5>{1, 1, 1, 1, 1});
    for (int t = 0; t < 200; ++t) g.tick();
    CHECK(hq.reserveHeld[0] == 1);
    CHECK(hq.reserveHeld[1] == 0);  // no higher ranks in the stock
    const NodePos at{hq.pos[0], hq.pos[1]};
    g.submit(cmd::SetReserve{0, at, 0, +1});
    for (int t = 0; t < 200; ++t) g.tick();
    CHECK(hq.reserveWanted[0] == 2);
    CHECK(hq.reserveHeld[0] == 2);
    // Fewer wanted: the ones too many go back into the stock (at once).
    const int stocked = privates();
    g.submit(cmd::SetReserve{0, at, 0, -1});
    g.submit(cmd::SetReserve{0, at, 0, -1});
    g.tick();
    CHECK(hq.reserveWanted[0] == 0);
    CHECK(hq.reserveHeld[0] == 0);
    CHECK(privates() == stocked + 2);
    // At most 15.
    for (int k = 0; k < 20; ++k) g.submit(cmd::SetReserve{0, at, 4, +1});
    g.tick();
    CHECK(hq.reserveWanted[4] == Building::kReserveMax);
}

TEST_CASE("geologist: a sign gives way to a flag or a building") {
    Game g(flatMap(40, 40), 7);
    const NodePos a{16, 22}, b{22, 22};
    for (NodePos p : {a, b}) g.worldForTesting().setObject(p, 0xD800 | 0x05);  // signs
    REQUIRE(g.buildingFits(b, 0));
    g.submit(cmd::PlaceFlag{0, a});
    g.submit(cmd::PlaceBuilding{0, b, 0});
    g.tick();
    CHECK(g.network().flagAt(a));
    CHECK((g.world().object(b) & 0xC000) == kObjectBuilding);
}

TEST_CASE("territory: what stands on land taken by a new military building goes") {
    Game g(twoPlayerMap(36), 11);
    // Player 1's woodcutter near its western border, with a road to its headquarters.
    const NodePos cutter{29, 20};
    REQUIRE(g.world().owner(cutter) == 1);
    auto cid = g.addBuildingForTesting(1, cutter, 0, true);
    REQUIRE(cid);
    // Player 0's guardhouse at its eastern edge, manned over a road from its headquarters.
    NodePos guard{0, 0};
    for (int x = 25; x > 18 && guard.x == 0; --x)
        if (g.world().owner({x, 20}) == 0 && g.buildingFits({x, 20}, 26)) guard = {x, 20};
    REQUIRE(guard.x != 0);
    fullOccupation(g, 0);
    g.submit(cmd::PlaceBuilding{0, guard, 26});
    g.submit(cmd::BuildRoad{0, g.world().neighbour({16, 20}, Dir::SouthEast), g.world().neighbour(guard, Dir::SouthEast)}, 1);
    int t = 0;
    for (; t < 20000 && !(g.buildings().size() > 3 && g.buildings()[3].occupied); ++t) g.tick();
    REQUIRE(g.buildings().size() > 3);
    REQUIRE(g.buildings()[3].occupied);
    MESSAGE("guardhouse at " << guard.x << " occupied after " << t << " steps; the woodcutter's node now belongs to " << int(g.world().owner(cutter)));
    if (g.world().owner(cutter) != 1) {
        // Taken: the woodcutter burns and its flag goes.
        CHECK_FALSE(g.buildings()[*cid].used);
    }
    // Flags only where their player still owns the land.
    for (std::size_t i = 0; i < g.network().flagCount(); ++i)
        if (const Flag* f = g.network().flag(static_cast<u16>(i))) CHECK(g.world().owner(f->pos) == f->player);
    // Nothing of player 1 is left on player 0's land.
    for (const Building& b : g.buildings())
        if (b.used) CHECK(g.world().owner({b.pos[0], b.pos[1]}) == b.player);
}

TEST_SUITE_END();
