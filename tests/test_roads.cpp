// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest/doctest.h"
#include "sim/build_quality.h"
#include "sim/roads.h"

using namespace s2;

namespace {

World meadow(int w, int h) {
    World world(w, h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            world.setTerrain({x, y}, 0x08, 0x08);
            world.setAltitude({x, y}, 10);
        }
    updateBuildQualityAll(world);
    updateBuildQualityAll(world);
    return world;
}

}  // namespace

TEST_CASE("neighbours: six directions and back") {
    World w = meadow(10, 10);
    for (int y : {4, 5})
        for (int d = 0; d < kDirections; ++d) {
            NodePos p{4, y};
            NodePos n = w.neighbour(p, static_cast<Dir>(d));
            CHECK(w.neighbour(n, opposite(static_cast<Dir>(d))) == p);
        }
    CHECK(w.neighbour({0, 0}, Dir::West) == NodePos{9, 0});  // wraps
}

TEST_CASE("flags: not next to each other") {
    World w = meadow(16, 16);
    CHECK(placeFlag(w, {5, 5}, 1));
    CHECK_FALSE(placeFlag(w, {6, 5}, 2));  // east neighbour
    CHECK_FALSE(flagAllowed(w, w.neighbour({5, 5}, Dir::SouthWest)));
    CHECK(placeFlag(w, {7, 5}, 3));        // two steps away is fine
}

TEST_CASE("roads: route, layer bits, quality") {
    World w = meadow(16, 16);
    REQUIRE(placeFlag(w, {3, 6}, 1));
    REQUIRE(placeFlag(w, {8, 6}, 2));
    auto route = findRoadRoute(w, {3, 6}, {8, 6}, RoadType::Normal);
    REQUIRE(route);
    CHECK(route->size() == 5);
    placeRoad(w, {3, 6}, *route, RoadType::Normal);
    NodePos p{3, 6};
    for (Dir d : *route) {
        CHECK(roadSegment(w, p, d) == RoadType::Normal);
        NodePos n = w.neighbour(p, d);
        CHECK(roadSegment(w, n, opposite(d)) == RoadType::Normal);
        p = n;
    }
    CHECK(p == NodePos{8, 6});
    // middle of the road: marked, has-road bit, at most a flag
    NodePos mid{5, 6};
    CHECK(nodeHasRoad(w, mid));
    CHECK(qualityOf(w.quality(mid)) <= BuildQuality::Flag);
    // a second road may not cross the first except at a flag
    auto cross = findRoadRoute(w, {5, 3}, {5, 9}, RoadType::Normal, 8);
    if (cross) {
        NodePos q{5, 3};
        for (Dir d : *cross) {
            q = w.neighbour(q, d);
            if (!(q == NodePos{5, 9})) CHECK_FALSE(nodeHasRoad(w, q));
        }
    }
}

TEST_CASE("roads: terrain steps") {
    World w = meadow(16, 16);
    // make the triangles around (8,8) water
    for (int y = 6; y <= 10; ++y)
        for (int x = 6; x <= 10; ++x) w.setTerrain({x, y}, 0x05, 0x05);
    updateBuildQualityAll(w);
    CHECK_FALSE(nodeHasWalkableTerrain(w, {8, 8}));
    CHECK(seaStepPossible(w, {8, 8}, Dir::East));
    CHECK_FALSE(landStepPossible(w, {8, 8}, Dir::East));
    CHECK_FALSE(nodePassable(w, {8, 8}));
    CHECK(landStepPossible(w, {2, 2}, Dir::East));
}
