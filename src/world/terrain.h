#pragma once

#include "core/types.h"

namespace s2 {

// Map geometry, in original-resolution pixels.
namespace geom {
constexpr int kTriangleWidth = 56;   // horizontal distance between nodes
constexpr int kTriangleHeight = 28;  // vertical distance between node rows
constexpr int kHeightFactor = 5;     // pixels per altitude unit
}  // namespace geom

enum class TerrainKind : u8 { Land, Mountain, Water, Lava, Snow, Swamp, Desert, Unknown };

// Edge blend style drawn where two terrains meet. The value is also the draw
// priority: the terrain with the higher edge draws its strip over the other.
enum class TerrainEdge : u8 { None = 0, Water = 1, Meadow = 2, Desert = 3, Mountain = 4, Snow = 5 };

// Edge strips in the atlas: 64x16 at x=192, solid at the top (the shared edge),
// fading out toward the bottom. Index 0 is transparent.
constexpr int kEdgeStripX = 192;
constexpr int kEdgeStripW = 64;
constexpr int kEdgeStripH = 16;
int edgeStripY(TerrainEdge e);

// One terrain type: where its texture lives in the landscape atlas (TEX?.LBM)
// and what it is. Square textures are 48x48 tiles; water and lava are 56x56
// diamonds whose upper/lower halves map onto the two triangle orientations.
struct TerrainInfo {
    const char* name;
    TerrainKind kind;
    int texX, texY;
    bool diamond;
    TerrainEdge edge;
};

constexpr int kTerrainTileSize = 48;
constexpr int kTerrainDiamondSize = 56;

// Terrain byte from the map: low 6 bits = terrain id, 0x40 = harbor flag.
constexpr u8 kTerrainIdMask = 0x3F;
constexpr u8 kTerrainHarborFlag = 0x40;

const TerrainInfo& terrainInfo(u8 terrainByte);

}  // namespace s2
