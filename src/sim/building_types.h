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
    bool military() const { return territoryRadius() > 0; }
};

const BuildingTypeInfo& buildingType(int type);

}  // namespace s2
