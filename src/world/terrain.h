// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

namespace s2 {

// Map geometry, in original-resolution pixels.
namespace geom {
constexpr int kTriangleWidth = 56;   // horizontal distance between nodes
constexpr int kTriangleHeight = 28;  // vertical distance between node rows
constexpr int kHeightFactor = 5;     // pixels per altitude unit
}  // namespace geom

// Gameplay class of a terrain (same for every landscape set).
enum class TerrainKind : u8 { Land, Mountain, Water, Lava, Snow, Swamp, Desert, Unknown };

constexpr int kLandscapeSets = 3;  // greenland, wasteland, winter

// Edge strips in the atlas: 64x16 at x=192, y = 176 + 16 * style, solid at the
// top (the shared edge), fading toward the bottom. Index 0 is transparent.
// Style 4 (water) is drawn unlit.
constexpr int kEdgeStripX = 192;
constexpr int kEdgeStripW = 64;
constexpr int kEdgeStripH = 16;
constexpr int kEdgeStripY0 = 176;
constexpr int kEdgeStyles = 5;
constexpr int kEdgeStyleUnlit = 4;

// Texture coordinate in 8.8 fixed point (atlas pixels * 256).
struct TexCoord {
    u16 u, v;
};

// One terrain id. See docs/formats/terrain.md.
struct TerrainInfo {
    const char* name;
    TerrainKind kind;
    u8 group;                       // terrain class byte used when terrains meet
    u8 edge[kLandscapeSets];        // edge strip style per landscape set (0..4)
    bool unlit;                     // drawn at neutral light, ignoring shading (water, lava)
    // Upward triangle: node, bottom-right, bottom-left.
    // Downward triangle: node, right, bottom-right.
    TexCoord up[3];
    TexCoord down[3];
};

// Terrain byte from the map: low 6 bits = terrain id, 0x40 = flag (see docs).
constexpr u8 kTerrainIdMask = 0x3F;
constexpr int kTerrainIds = 23;

const TerrainInfo& terrainInfo(u8 terrainByte);

constexpr int kTerrainGroups = 14;

// True if, where triangle `self` borders triangle `neighbour`, the neighbour's
// edge strip is drawn into `self`.
bool neighbourEdgeOverlays(int landscape, u8 selfTerrain, u8 neighbourTerrain);

}  // namespace s2
