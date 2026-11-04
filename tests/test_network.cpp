// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest/doctest.h"
#include "sim/build_quality.h"
#include "sim/network.h"

using namespace s2;

namespace {

World meadow(int w, int h) {
    World world(w, h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) world.setTerrain({x, y}, 0x08, 0x08), world.setAltitude({x, y}, 10);
    updateBuildQualityAll(world);
    updateBuildQualityAll(world);
    return world;
}

}  // namespace

TEST_CASE("network: connect two flags") {
    World w = meadow(20, 20);
    RoadNetwork net(w);
    auto a = net.addFlag({4, 8}, 0);
    REQUIRE(a);
    u16 roadId = kNone;
    REQUIRE(net.connect(*a, {10, 8}, RoadType::Normal, &roadId) == RoadError::None);
    const Road* r = net.road(roadId);
    REQUIRE(r);
    auto b = net.flagAt({10, 8});
    REQUIRE(b);  // a flag was placed at the target
    CHECK(r->startFlag == *a);
    CHECK(r->endFlag == *b);
    CHECK(r->nodes.size() == 5);
    CHECK(net.flag(*a)->neighbourFlag[static_cast<int>(Dir::East)] == *b);
    CHECK(net.flag(*b)->neighbourFlag[static_cast<int>(Dir::West)] == *a);
    CHECK(net.flag(*a)->road[static_cast<int>(Dir::East)] == roadId);
}

TEST_CASE("network: errors") {
    World w = meadow(20, 20);
    RoadNetwork net(w);
    auto a = net.addFlag({4, 8}, 0);
    auto b = net.addFlag({8, 8}, 0);
    REQUIRE(a);
    REQUIRE(b);
    std::vector<Dir> east(4, Dir::East);
    CHECK(net.addRoad(*a, *a, east, RoadType::Normal) == RoadError::SameFlag);
    CHECK(net.addRoad(*a, *b, std::vector<Dir>(3, Dir::East), RoadType::Normal) == RoadError::Invalid);
    REQUIRE(net.addRoad(*a, *b, east, RoadType::Normal) == RoadError::None);
    // a second road leaving A eastward is refused (direction slot taken)
    auto c = net.addFlag({7, 4}, 0);
    REQUIRE(c);
    CHECK(net.addRoad(*a, *c, {Dir::East, Dir::NorthEast, Dir::NorthEast, Dir::NorthEast, Dir::NorthEast}, RoadType::Normal) ==
          RoadError::StartDirTaken);
    CHECK_FALSE(net.addFlag({5, 8}, 0));  // next to flag A and on the road
}

TEST_CASE("network: removable decorations disappear under roads") {
    World w = meadow(20, 20);
    w.setObject({6, 8}, 0xC805);  // decoration 0x05: removable
    updateBuildQualityAll(w);
    RoadNetwork net(w);
    auto a = net.addFlag({4, 8}, 0);
    REQUIRE(a);
    std::vector<Dir> east(4, Dir::East);
    auto b = net.addFlag({8, 8}, 0);
    REQUIRE(b);
    REQUIRE(net.addRoad(*a, *b, east, RoadType::Normal) == RoadError::None);
    CHECK(w.object({6, 8}) == 0);
}

TEST_CASE("network: remove a road and reuse its id") {
    World w = meadow(20, 20);
    RoadNetwork net(w);
    auto a = net.addFlag({4, 8}, 0);
    auto b = net.addFlag({8, 8}, 0);
    REQUIRE(a);
    REQUIRE(b);
    u8 qualityBefore = w.quality({6, 8});
    u16 id = kNone;
    REQUIRE(net.addRoad(*a, *b, std::vector<Dir>(4, Dir::East), RoadType::Normal, &id) == RoadError::None);
    CHECK(nodeHasRoad(w, {6, 8}));
    REQUIRE(net.removeRoad(id));
    CHECK_FALSE(net.road(id));
    CHECK(w.roads({6, 8}) == 0);
    CHECK(w.roads({5, 8}) == 0);
    CHECK_FALSE(nodeHasRoad(w, {6, 8}));
    CHECK(w.quality({6, 8}) == qualityBefore);
    CHECK(net.flag(*a)->road[static_cast<int>(Dir::East)] == kNone);
    u16 id2 = kNone;
    REQUIRE(net.addRoad(*a, *b, std::vector<Dir>(4, Dir::East), RoadType::Normal, &id2) == RoadError::None);
    CHECK(id2 == id);
}

TEST_CASE("network: a road used 100 times becomes a donkey road") {
    World w = meadow(20, 20);
    RoadNetwork net(w);
    auto a = net.addFlag({4, 8}, 0);
    REQUIRE(a);
    u16 roadId = kNone;
    REQUIRE(net.connect(*a, {10, 8}, RoadType::Normal, &roadId) == RoadError::None);
    for (int i = 0; i < 99; ++i) CHECK_FALSE(net.countUse(roadId));
    net.decayTraffic();  // 98
    CHECK_FALSE(net.countUse(roadId));
    CHECK(net.countUse(roadId));  // the 100th
    const Road* r = net.road(roadId);
    CHECK(r->type == RoadType::Donkey);
    CHECK(net.flag(r->startFlag)->type == 2);
    CHECK(net.flag(r->endFlag)->type == 2);
    CHECK((w.roads({4, 8}) & 3) == static_cast<u8>(RoadType::Donkey));  // the road layer says so too
    CHECK_FALSE(net.countUse(roadId));  // only once
}

TEST_CASE("network: routes weigh road length, missing carriers and crowded flags") {
    World w = meadow(30, 30);
    RoadNetwork net(w);
    auto a = net.addFlag({4, 8}, 0);
    REQUIRE(a);
    u16 direct = kNone, viaC1 = kNone, viaC2 = kNone;
    REQUIRE(net.connect(*a, {12, 8}, RoadType::Normal, &direct) == RoadError::None);   // 7 nodes
    auto b = net.flagAt({12, 8});
    REQUIRE(b);
    REQUIRE(net.connect(*a, {8, 12}, RoadType::Normal, &viaC1) == RoadError::None);
    auto c = net.flagAt({8, 12});
    REQUIRE(c);
    REQUIRE(net.connect(*c, {12, 8}, RoadType::Normal, &viaC2) == RoadError::None);
    const int lenDirect = static_cast<int>(net.road(direct)->nodes.size()) + 1;
    const int lenVia = static_cast<int>(net.road(viaC1)->nodes.size() + net.road(viaC2)->nodes.size()) + 2;
    REQUIRE(lenDirect < lenVia);
    REQUIRE(lenVia < lenDirect + 10);
    // no carriers anywhere: the shorter road wins
    CHECK(net.nextRoadToward(*a, *b) == direct);
    // the detour has carriers, the direct road not yet: the detour is cheaper
    net.mutableRoad(viaC1)->carrierArrived = true;
    net.mutableRoad(viaC2)->carrierArrived = true;
    CHECK(net.nextRoadToward(*a, *b) == viaC1);
    // a busy direct road (load) versus an idle detour
    net.mutableRoad(direct)->carrierArrived = true;
    CHECK(net.nextRoadToward(*a, *b) == direct);
    net.mutableRoad(direct)->load = 20;
    CHECK(net.nextRoadToward(*a, *b) == viaC1);
}
