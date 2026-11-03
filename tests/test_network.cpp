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
