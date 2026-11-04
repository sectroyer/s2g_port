// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest/doctest.h"
#include "world/map_objects.h"
#include "world/terrain.h"

using namespace s2;

TEST_CASE("map objects: trees") {
    // grown tree of species 5 (type 0xC5, index 0x70 | frame 3)
    MapObject t = decodeMapObject(0x73, 0xC5);
    REQUIRE(t.kind == MapObjectKind::Tree);
    MapObjectSprite s = mapObjectSprite(t, 0);
    CHECK(s.sprite.index == 200 + 15 * 5 + 3);
    CHECK(s.shadow.index == s.sprite.index + 150);
    CHECK(mapObjectSprite(t, 6).sprite.index == 200 + 15 * 5 + 1);  // frame wraps at 8
    // growing (stage 1) and falling (bit 3)
    CHECK(mapObjectSprite(decodeMapObject(0x10, 0xC4), 0).sprite.index == 208 + 1);
    CHECK(mapObjectSprite(decodeMapObject(0x38, 0xC4), 0).sprite.index == 211 + 3);
}

TEST_CASE("map objects: granite, decorations") {
    MapObjectSprite g = mapObjectSprite(decodeMapObject(4, 0xCD), 0);
    CHECK(g.sprite.index == 515 + 6 + 4);
    CHECK(g.shadow.index == g.sprite.index + 100);
    MapObject rock = decodeMapObject(0x0B, 0xC8);
    CHECK(rock.blocksBuilding);
    CHECK(mapObjectSprite(rock, 0).sprite.index == 511);
    CHECK_FALSE(decodeMapObject(0x00, 0xC8).blocksBuilding);
    CHECK(mapObjectSprite(decodeMapObject(0x22, 0xC8), 0).sprite.index == 550);
    CHECK(mapObjectSprite(decodeMapObject(0x15, 0xC8), 0).sprite.archive == SpriteArchive::Mission);
    CHECK(decodeMapObject(0, 0).kind == MapObjectKind::None);
}

TEST_CASE("terrain: edge overlay rule" * doctest::test_suite("game_tables")) {
    CHECK_FALSE(neighbourEdgeOverlays(0, 0x08, 0x08));  // same terrain
    // greenland: meadow (group 0) gets the mountain (group 2) edge
    CHECK(neighbourEdgeOverlays(0, 0x08, 0x01));
    // greenland: water (group 7) neighbour does not draw into meadow
    CHECK_FALSE(neighbourEdgeOverlays(0, 0x08, 0x05));
    CHECK(terrainInfo(0x05).unlit);
    CHECK(terrainInfo(0x45).group == terrainInfo(0x05).group);  // flag bits ignored
}
