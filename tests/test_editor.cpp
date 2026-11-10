// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest/doctest.h"
#include "editor/edit_map.h"
#include "core/text_encoding.h"
#include "sim/build_quality.h"

#include <cstdlib>

using namespace s2;

namespace {
constexpr int kMeadow = 9;  // the editor's first meadow
int maxStep(const EditMap& e) {
    int m = 0;
    for (int y = 0; y < e.height(); ++y)
        for (int x = 0; x < e.width(); ++x)
            for (int d = 0; d < kDirections; ++d)
                m = std::max(m, std::abs(e.altitude({x, y}) - e.altitude(e.neighbour({x, y}, static_cast<Dir>(d)))));
    return m;
}
}  // namespace

TEST_CASE("editor: a new world") {
    EditMap e = EditMap::newWorld(70, 40, 0, kMeadow, "Test", "Nobody");
    CHECK(e.width() == 64);
    CHECK(e.height() == 32);
    CHECK(e.file().players == 3);
    // Water along the edges, the chosen meadow inside, all at height 10.
    CHECK((e.flags({0, 0}) & terrain_mask::kAllWater) != 0);
    CHECK((e.flags({2, 16}) & terrain_mask::kAllWater) != 0);
    CHECK((e.flags({32, 16}) & terrain_mask::kAllBuildable) != 0);
    CHECK(e.altitude({32, 16}) == 10);
    CHECK((e.at(MapFile::BuildQuality, {32, 16}) & 7) == 4);
    // Written and read again.
    const MapFile back = parseMap(writeMap(e.file()));
    CHECK(back.width == 64);
    CHECK(back.title == "Test");
    CHECK(back.layers == e.file().layers);
}

TEST_CASE("editor: heights keep steps of at most 5") {
    EditMap e = EditMap::newWorld(64, 64, 0, kMeadow, "", "");
    EditMap::Brush b;
    b.mode = EditMap::Mode::Height;
    b.size = 0;
    for (int i = 0; i < 100; ++i) e.apply({32, 32}, b);
    CHECK(e.altitude({32, 32}) == 60);
    CHECK(maxStep(e) <= 5);
    // Nothing near the edge is edited.
    e.apply({2, 2}, b);
    CHECK(e.altitude({2, 2}) == 10);
    b.reverse = true;
    for (int i = 0; i < 100; ++i) e.apply({32, 32}, b);
    CHECK(e.altitude({32, 32}) == 0);
    CHECK(maxStep(e) <= 5);
}

TEST_CASE("editor: objects, headquarters and the world test") {
    EditMap e = EditMap::newWorld(64, 64, 0, kMeadow, "", "");
    e.setPlayers(2);
    auto lines = e.test();
    CHECK(lines.front().text == 73);  // player 1 not positioned
    CHECK(e.testFailed());
    e.placeHeadquarters({20, 20}, 0);
    e.placeHeadquarters({24, 20}, 1);
    lines = e.test();
    CHECK(lines.front().text == 75);  // too close
    e.placeHeadquarters({44, 40}, 1);
    CHECK(e.object({24, 20}) == 0);   // the old marker is gone
    CHECK(e.object({44, 40}) == 0x8001);
    CHECK(!e.testFailed());
    CHECK(e.test().back().text == 77);
    // A tree is not placed on an occupied node; erasing keeps the headquarters.
    e.placeTree({30, 30}, 0, false);
    CHECK((e.object({30, 30}) & 0xFC00) == 0xC400);
    e.erase({44, 40});
    CHECK(e.object({44, 40}) == 0x8001);
    e.placeTree({44, 40}, 0, false);
    CHECK(e.object({44, 40}) == 0x8001);
    // Granite of size 1..6.
    e.placeObject({34, 30}, 0, false);
    const u16 g = e.object({34, 30});
    CHECK((g & 0xFE00) == 0xCC00);
    CHECK((g & 0xFF) >= 1);
    CHECK((g & 0xFF) <= 6);
}

TEST_CASE("editor: typed text in the game's letters") {
    // As the Polish edition stores its titles (OMAP05.WLD: "Gorączka Złota!").
    CHECK(utf8ToGameText("Gor\xc4\x85" "czka Z\xc5\x82ota!") == std::string("Gor\xb9" "czka Z\xb3ota!"));
    CHECK(gameTextToUtf8(utf8ToGameText("\xc5\x81\xc4\x85" "czka \xc5\xbb\xc3\xb3\xc5\x82w")) == "\xc5\x81\xc4\x85" "czka \xc5\xbb\xc3\xb3\xc5\x82w");
    CHECK(utf8ToGameText("a\xe2\x98\x83" "b") == "ab");  // no byte for a snowman
}
