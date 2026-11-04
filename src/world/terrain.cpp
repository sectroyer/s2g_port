// SPDX-License-Identifier: GPL-3.0-or-later
#include "world/terrain.h"

#include "core/exe_tables.h"

namespace s2 {

namespace {

// Terrain properties and texture triangles as the original game defines them.
constexpr TerrainInfo kTerrains[kTerrainIds] = {
    /* 0x00 */ {"savannah", TerrainKind::Land, 1, {3, 3, 3}, false, {{4096, 24592}, {8175, 32751}, {16, 32751}}, {{16, 24592}, {8175, 24592}, {4096, 32751}}},
    /* 0x01 */ {"mountain 1", TerrainKind::Mountain, 2, {1, 3, 1}, false, {{4096, 12304}, {8175, 20463}, {16, 20463}}, {{16, 12304}, {8175, 12304}, {4096, 20463}}},
    /* 0x02 */ {"snow", TerrainKind::Snow, 4, {0, 0, 4}, false, {{4096, 16}, {8175, 8175}, {16, 8175}}, {{16, 16}, {8175, 16}, {4096, 8175}}},
    /* 0x03 */ {"swamp", TerrainKind::Swamp, 5, {3, 0, 4}, false, {{28672, 16}, {32751, 8175}, {24592, 8175}}, {{24592, 16}, {32751, 16}, {28672, 8175}}},
    /* 0x04 */ {"desert 1", TerrainKind::Desert, 6, {2, 2, 2}, false, {{16384, 16}, {20463, 8175}, {12304, 8175}}, {{12304, 16}, {20463, 16}, {16384, 8175}}},
    /* 0x05 */ {"water", TerrainKind::Water, 7, {4, 1, 4}, true, {{49535, 19327}, {56191, 12671}, {62847, 19327}}, {{56191, 26239}, {49535, 19583}, {62847, 19583}}},
    /* 0x06 */ {"water (buildable)", TerrainKind::Water, 8, {4, 4, 4}, true, {{49535, 19327}, {56191, 12671}, {62847, 19327}}, {{56191, 26239}, {49535, 19583}, {62847, 19583}}},
    /* 0x07 */ {"desert 2", TerrainKind::Desert, 9, {2, 2, 2}, false, {{16384, 16}, {20463, 8175}, {12304, 8175}}, {{12304, 16}, {20463, 16}, {16384, 8175}}},
    /* 0x08 */ {"meadow 1", TerrainKind::Land, 0, {3, 3, 3}, false, {{16384, 24592}, {20463, 32751}, {12304, 32751}}, {{12304, 24592}, {20463, 24592}, {16384, 32751}}},
    /* 0x09 */ {"meadow 2", TerrainKind::Land, 0, {3, 3, 3}, false, {{28672, 24592}, {32751, 32751}, {24592, 32751}}, {{24592, 24592}, {32751, 24592}, {28672, 32751}}},
    /* 0x0A */ {"meadow 3", TerrainKind::Land, 0, {3, 3, 3}, false, {{40960, 24592}, {45039, 32751}, {36880, 32751}}, {{36880, 24592}, {45039, 24592}, {40960, 32751}}},
    /* 0x0B */ {"mountain 2", TerrainKind::Mountain, 3, {1, 3, 1}, false, {{16384, 12304}, {20463, 20463}, {12304, 20463}}, {{12304, 12304}, {20463, 12304}, {16384, 20463}}},
    /* 0x0C */ {"mountain 3", TerrainKind::Mountain, 2, {1, 3, 1}, false, {{28672, 12304}, {32751, 20463}, {24592, 20463}}, {{24592, 12304}, {32751, 12304}, {28672, 20463}}},
    /* 0x0D */ {"mountain 4", TerrainKind::Mountain, 3, {1, 3, 1}, false, {{40960, 12304}, {45039, 20463}, {36880, 20463}}, {{36880, 12304}, {45039, 12304}, {40960, 20463}}},
    /* 0x0E */ {"steppe", TerrainKind::Land, 10, {2, 2, 3}, false, {{4096, 36880}, {8175, 45039}, {16, 45039}}, {{16, 36880}, {8175, 36880}, {4096, 45039}}},
    /* 0x0F */ {"flower meadow", TerrainKind::Land, 0, {3, 3, 3}, false, {{40960, 16}, {45039, 8175}, {36880, 8175}}, {{36880, 16}, {45039, 16}, {40960, 8175}}},
    /* 0x10 */ {"lava", TerrainKind::Lava, 11, {2, 4, 0}, true, {{49535, 33663}, {56191, 27007}, {62847, 33663}}, {{56191, 40575}, {49535, 33919}, {62847, 33919}}},
    /* 0x11 */ {"none", TerrainKind::Unknown, 12, {2, 2, 2}, false, {{256, 65024}, {0, 65024}, {0, 65280}}, {{256, 65024}, {0, 65024}, {0, 65280}}},
    /* 0x12 */ {"mountain meadow", TerrainKind::Land, 8, {1, 0, 0}, false, {{16384, 36880}, {20463, 45039}, {12304, 45039}}, {{12304, 36880}, {20463, 36880}, {16384, 45039}}},
    /* 0x13 */ {"water (no ships)", TerrainKind::Water, 13, {4, 4, 4}, true, {{49535, 19327}, {56191, 12671}, {62847, 19327}}, {{56191, 26239}, {49535, 19583}, {62847, 19583}}},
    /* 0x14 */ {"lava 2", TerrainKind::Lava, 11, {2, 2, 0}, true, {{20736, 57104}, {24559, 60911}, {16912, 60911}}, {{16912, 61200}, {24559, 61200}, {20736, 65007}}},
    /* 0x15 */ {"lava 3", TerrainKind::Lava, 11, {2, 2, 0}, true, {{29184, 57104}, {33007, 60911}, {25360, 60911}}, {{25360, 61200}, {33007, 61200}, {29184, 65007}}},
    /* 0x16 */ {"lava 4", TerrainKind::Lava, 11, {2, 2, 0}, true, {{37632, 57104}, {41455, 60911}, {33808, 60911}}, {{33808, 61200}, {41455, 61200}, {37632, 65007}}},
};


}  // namespace

bool neighbourEdgeOverlays(int landscape, u8 selfTerrain, u8 neighbourTerrain) {
    u8 a = selfTerrain & kTerrainIdMask, b = neighbourTerrain & kTerrainIdMask;
    if (a == b) return false;
    const TerrainInfo& s = terrainInfo(a);
    const TerrainInfo& n = terrainInfo(b);
    if (s.group >= kTerrainGroups || n.group >= kTerrainGroups || landscape < 0 || landscape >= kLandscapeSets) return false;
    // [self group][landscape][neighbour group] in the imported table: 1 = the
    // neighbour's edge is not drawn into self.
    return exeTableU8(ExeTable::EdgeBlocked, static_cast<std::size_t>((s.group * kLandscapeSets + landscape) * kTerrainGroups + n.group)) != 1;
}

const TerrainInfo& terrainInfo(u8 terrainByte) {
    u8 id = terrainByte & kTerrainIdMask;
    return id < kTerrainIds ? kTerrains[id] : kTerrains[0x11];
}

}  // namespace s2
