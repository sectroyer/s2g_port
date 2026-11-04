// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest/doctest.h"
#include "sim/settings.h"

using namespace s2;

TEST_CASE("settings: defaults follow the game's tables") {
    PlayerSettings s = PlayerSettings::defaults();
    CHECK(s.construction[1] == 100);
    CHECK(s.weight[15][11] == 100);  // mint, coal
    CHECK(s.weight[10][4] == 50);    // mill, grain
    CHECK(s.distribution[0][0] == s.weight[21][7]);
    CHECK(s.distribution[4][0] == 100);  // boards for construction
    CHECK(s.tools[4] == 70);             // hammer
    // Coins go first, boats last.
    CHECK(s.transportGroupAt(0) == wareGroup(15));
    CHECK(s.transportGroupAt(13) == wareGroup(30));
}

TEST_CASE("settings: sliders change the weights, ranks swap") {
    PlayerSettings s = PlayerSettings::defaults();
    s.setDistribution(0, 1, 5);  // food for the coal mine
    for (u8 w : kFoodWares) CHECK(s.weight[20][w] == 5);
    s.setDistribution(4, 0, 30);  // boards for construction
    CHECK(s.construction[1] == 30);
    s.setDistribution(1, 9, 30);  // no such slot: nothing happens
    const int coins = wareGroup(15), wood = wareGroup(0);
    const int woodRank = s.transport[static_cast<std::size_t>(wood)];
    s.setTransportRank(wood, 0);
    CHECK(s.transport[static_cast<std::size_t>(wood)] == 0);
    CHECK(s.transport[static_cast<std::size_t>(coins)] == woodRank);
}
