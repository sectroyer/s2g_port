// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sim/world.h"

namespace s2 {

// Quality layer byte: low 3 bits = BuildQuality; the high bits are kept/set
// as the original does (0x80 preserved; 0x40/0x20/0x10/0x08 status bits).
constexpr u8 kQualityMask = 0x07;
constexpr u8 kQualityPreserved = 0x80;
constexpr u8 kQualityNoFlag = 0x20;  // set when no flag may be placed here

inline BuildQuality qualityOf(u8 layerByte) { return static_cast<BuildQuality>(layerByte & kQualityMask); }

// Terrain classification of the six triangles around a node: "any" bits
// (some triangle is ...) OR'ed with "all" bits (every triangle is ...).
namespace terrain_mask {
constexpr u32 kAllSwamp = 0x10, kAnySwamp = 0x20, kAllWater = 0x40, kAnyWater = 0x80;
constexpr u32 kAllMountain = 0x100, kAnyMountain = 0x200, kAllSnow = 0x400, kAnySnow = 0x800;
constexpr u32 kAllDesert = 0x1000, kAnyDesert = 0x2000, kAllBuildable = 0x4000, kAnyLand = 0x8000;
constexpr u32 kAllDesert2 = 0x10000, kAnyDesert2 = 0x20000, kAllLava = 0x40000, kAnyLava = 0x80000;
constexpr u32 kAllPlainLand = 0x100000, kAnyNoShipWater = 0x200000;
}  // namespace terrain_mask

u32 terrainMaskAround(const World& w, NodePos p);
// The same from the six terrain bytes (in World::trianglesAround's order).
u32 terrainMaskOf(const std::array<u8, 6>& triangles);
// Water next to the node (the game's test for landing flags and water
// ways): two neighbouring triangles around it are both water.
bool waterNextTo(const World& w, NodePos p);

// Flags and buildings occupy the object layer as 0x8000 | id (class 0x80..0xBF).
constexpr u16 kObjectFlagOrBuilding = 0x8000;
inline bool isFlagOrBuildingAt(const World& w, NodePos p) { return (w.object(p) & 0xC000) == 0x8000; }

// Recomputes the quality byte of one node from the current world state
// (reads the stored quality of its south-east neighbour).
void updateBuildQuality(World& w, NodePos p);

// Recomputes every node, row by row.
void updateBuildQualityAll(World& w);

}  // namespace s2
