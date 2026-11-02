#include "world/terrain.h"

namespace s2 {

namespace {

constexpr TerrainInfo kUnknown{"unknown", TerrainKind::Unknown, 0, 0, false, TerrainEdge::None};

// Indexed by terrain id (map byte & 0x3F). See docs/formats/map.md.
constexpr TerrainInfo kTerrains[] = {
    /* 0x00 */ {"savannah", TerrainKind::Land, 0, 96, false, TerrainEdge::Desert},
    /* 0x01 */ {"mountain1", TerrainKind::Mountain, 0, 48, false, TerrainEdge::Mountain},
    /* 0x02 */ {"snow", TerrainKind::Snow, 0, 0, false, TerrainEdge::Snow},
    /* 0x03 */ {"swamp", TerrainKind::Swamp, 96, 0, false, TerrainEdge::Meadow},
    /* 0x04 */ {"desert1", TerrainKind::Desert, 48, 0, false, TerrainEdge::Desert},
    /* 0x05 */ {"water", TerrainKind::Water, 192, 48, true, TerrainEdge::Water},
    /* 0x06 */ {"water (buildable)", TerrainKind::Water, 192, 48, true, TerrainEdge::Water},
    /* 0x07 */ {"desert2", TerrainKind::Desert, 48, 0, false, TerrainEdge::Desert},
    /* 0x08 */ {"meadow1", TerrainKind::Land, 48, 96, false, TerrainEdge::Meadow},
    /* 0x09 */ {"meadow2", TerrainKind::Land, 96, 96, false, TerrainEdge::Meadow},
    /* 0x0A */ {"meadow3", TerrainKind::Land, 144, 96, false, TerrainEdge::Meadow},
    /* 0x0B */ {"mountain2", TerrainKind::Mountain, 48, 48, false, TerrainEdge::Mountain},
    /* 0x0C */ {"mountain3", TerrainKind::Mountain, 96, 48, false, TerrainEdge::Mountain},
    /* 0x0D */ {"mountain4", TerrainKind::Mountain, 144, 48, false, TerrainEdge::Mountain},
    /* 0x0E */ {"steppe", TerrainKind::Land, 0, 144, false, TerrainEdge::Desert},
    /* 0x0F */ {"flower meadow", TerrainKind::Land, 144, 0, false, TerrainEdge::Meadow},
    /* 0x10 */ {"lava", TerrainKind::Lava, 192, 104, true, TerrainEdge::None},
    /* 0x11 */ kUnknown,
    /* 0x12 */ {"mountain meadow", TerrainKind::Land, 48, 144, false, TerrainEdge::Meadow},
    /* 0x13 */ {"water (no ships)", TerrainKind::Water, 192, 48, true, TerrainEdge::Water},
    /* 0x14 */ {"lava2", TerrainKind::Lava, 192, 104, true, TerrainEdge::None},
    /* 0x15 */ {"lava3", TerrainKind::Lava, 192, 104, true, TerrainEdge::None},
    /* 0x16 */ {"lava4", TerrainKind::Lava, 192, 104, true, TerrainEdge::None},
};

}  // namespace

int edgeStripY(TerrainEdge e) {
    switch (e) {
        case TerrainEdge::Snow: return 176;
        case TerrainEdge::Mountain: return 192;
        case TerrainEdge::Desert: return 208;
        case TerrainEdge::Meadow: return 224;
        case TerrainEdge::Water: return 240;
        case TerrainEdge::None: break;
    }
    return -1;
}

const TerrainInfo& terrainInfo(u8 terrainByte) {
    static constexpr TerrainInfo kBuildableMountain{"mountain (buildable)", TerrainKind::Mountain, 0, 48, false, TerrainEdge::Mountain};
    u8 id = terrainByte & kTerrainIdMask;
    if (id < sizeof(kTerrains) / sizeof(kTerrains[0])) return kTerrains[id];
    if (id == 0x22) return kBuildableMountain;
    return kUnknown;
}

TexRect terrainTexRect(int landscape, const TerrainInfo& t) {
    struct Override {
        int landscape, x, y, w, h;
    };
    // Measured from TEX6.LBM (wasteland) and TEX7.LBM (winter).
    static constexpr Override kOverrides[] = {
        {1, 96, 0, 37, 37}, {1, 48, 144, 37, 37},
        {2, 0, 0, 37, 37},  {2, 96, 0, 37, 37}, {2, 144, 0, 45, 42}, {2, 0, 144, 44, 41},
    };
    if (t.diamond) return {t.texX, t.texY, kTerrainDiamondSize, kTerrainDiamondSize};
    for (const auto& o : kOverrides)
        if (o.landscape == landscape && o.x == t.texX && o.y == t.texY) return {o.x, o.y, o.w, o.h};
    return {t.texX, t.texY, kTerrainTileSize, kTerrainTileSize};
}

}  // namespace s2
