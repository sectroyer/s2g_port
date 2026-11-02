#include "doctest/doctest.h"
#include "sim/building_types.h"
#include "sim/territory.h"

using namespace s2;

TEST_CASE("building types: military radii from the original table") {
    CHECK(buildingType(kBuildingHeadquarters).territoryRadius() == 10);
    CHECK(buildingType(25).territoryRadius() == 9);
    CHECK(buildingType(28).territoryRadius() == 12);
    CHECK(buildingType(29).viewRadius() == 20);
    CHECK_FALSE(buildingType(0).military());
}

TEST_CASE("territory: an HQ claims land up to radius - 1") {
    World w(40, 40, 0);
    recomputeTerritory(w, {{{20, 20}, 0, 10, 0}});
    CHECK(w.owner({20, 20}) == 0);
    CHECK((w.influence({20, 20}) & 0x0F) == 10);
    CHECK(w.owner({29, 20}) == 0);         // 9 steps east
    CHECK(w.owner({30, 20}) == kNoOwner);  // 10 steps east
    CHECK((w.influence({29, 20}) & 0x0F) == 1);
    CHECK((w.influence({29, 20}) & 0x10) != 0);  // border edge to the east
}

TEST_CASE("territory: the stronger claim wins between two players") {
    World w(60, 30, 0);
    recomputeTerritory(w, {{{20, 10}, 0, 10, 0}, {{34, 10}, 1, 10, 1}});
    CHECK(w.owner({25, 10}) == 0);
    CHECK(w.owner({29, 10}) == 1);  // 5 from player 1, 9 from player 0
    CHECK(w.owner({27, 10}) == 0);  // equal strength: the first claim keeps it
}
