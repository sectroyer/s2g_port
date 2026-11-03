#pragma once

#include "core/types.h"

#include <array>

namespace s2 {

constexpr int kBuildingTypes = 32;
constexpr int kBuildingHeadquarters = 24;

// Building type record as the original game defines it (27 bytes). Only some
// fields are understood so far; the raw bytes are kept for the rest.
struct BuildingTypeInfo {
    std::array<u8, 27> raw;

    u8 category() const { return raw[0]; }            // 1 civil, 2 storage/HQ/harbour, 3 military
    int territoryRadius() const { return raw[18]; }    // 0 = claims no land
    int viewRadius() const { return raw[19]; }
    // Graphics id: the building's sprites are 250 + 5 * gfx in its nation archive
    // (+0 building, +1 shadow, +2 construction skeleton, +3 its shadow, +4 extra).
    int gfx() const { return raw[1]; }
    bool military() const { return territoryRadius() > 0; }
};

const BuildingTypeInfo& buildingType(int type);

// Buildings occupy the object layer as 0x4000 | id (class 0x40..0x7F).
constexpr u16 kObjectBuilding = 0x4000;

struct Building {
    bool used = false;
    int type = 0;
    int player = 0;
    int pos[2] = {0, 0};  // node x, y
    bool finished = true;
};

}  // namespace s2
