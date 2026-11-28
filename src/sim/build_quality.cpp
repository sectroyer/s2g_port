// SPDX-License-Identifier: GPL-3.0-or-later
#include "sim/build_quality.h"

#include "world/map_objects.h"
#include "world/terrain.h"

#include <cstdlib>

namespace s2 {

namespace {

using namespace terrain_mask;

struct GroupMasks {
    u32 any, all;
};

// Per terrain group (see terrain.h): bits contributed when some / every
// triangle around a node belongs to it.
constexpr GroupMasks kGroupMasks[kTerrainGroups] = {
    {kAnyLand, kAllBuildable | kAllPlainLand},  // 0 meadow
    {kAnyLand, kAllBuildable | kAllPlainLand},  // 1 savannah
    {kAnyMountain, kAllMountain},               // 2 mountain 1/3
    {kAnyMountain, kAllMountain},               // 3 mountain 2/4
    {kAnySnow, kAllSnow},                       // 4 snow
    {kAnySwamp, kAllSwamp},                     // 5 swamp
    {kAnyDesert, kAllDesert},                   // 6 desert 1
    {kAnyWater, kAllWater},                     // 7 water
    {kAnyLand, kAllBuildable},                  // 8 mountain meadow, buildable water
    {kAnyDesert2, kAllDesert2},                 // 9 desert 2
    {kAnyLand, kAllBuildable | kAllPlainLand},  // 10 steppe
    {kAnyLava, kAllLava},                       // 11 lava
    {0, 0},                                     // 12 none
    {kAnyNoShipWater, 0},                       // 13 water (no ships)
};

// Object classes by the high byte of the object word.
bool isTree(u16 o) { return (o & 0xFC00) == 0xC400; }
bool isDecoration(u16 o) { return (o & 0xFC00) == 0xC800; }
bool isGranite(u16 o) { return (o & 0xFC00) == 0xCC00; }
bool isField(u16 o) { return (o & 0xFC00) == 0xD000; }
bool isClassDC(u16 o) { return (o & 0xFC00) == 0xDC00; }
bool isClassE4(u16 o) { return (o & 0xFC00) == 0xE400; }
bool isFlagOrBuilding(u16 o) { return (o & 0xC000) == 0x8000; }
bool isClass40(u16 o) { return (o & 0xC000) == 0x4000; }

bool blockingDecoration(u16 o) {
    return isDecoration(o) && decodeMapObject(static_cast<u8>(o & 0xFF), static_cast<u8>(o >> 8)).blocksBuilding;
}

constexpr u8 kTerrainBlockedBit = 0x80;  // in the downward-triangle terrain byte

int altitudeOf(const World& w, NodePos p) { return w.altitude(p) & 0x7F; }

int maxSlope(const World& w, NodePos p) {
    int a = altitudeOf(w, p), m = 0;
    for (int d = 0; d < kDirections; ++d) m = std::max(m, std::abs(a - altitudeOf(w, w.neighbour(p, static_cast<Dir>(d)))));
    return m;
}

// Ring flags from the six neighbours.
constexpr u8 kRingFlagOrBuilding = 1, kRingObstacle = 2, kRingSouthEastBlocked = 4, kRingTree = 8;

}  // namespace

u32 terrainMaskAround(const World& w, NodePos p) { return terrainMaskOf(w.trianglesAround(p)); }

u32 terrainMaskOf(const std::array<u8, 6>& triangles) {
    u32 any = 0, all = 0xFFFFFFFF;
    for (u8 t : triangles) {
        const GroupMasks& m = kGroupMasks[terrainInfo(t).group % kTerrainGroups];
        any |= m.any;
        all &= m.all;
    }
    return any | all;
}

bool waterNextTo(const World& w, NodePos p) {
    const std::array<u8, 6> t = w.trianglesAround(p);
    auto water = [](u8 tri) { return terrainInfo(tri).group == 7; };
    for (std::size_t i = 0; i < t.size(); ++i)
        if (water(t[i]) && water(t[(i + 1) % t.size()])) return true;
    return false;
}

void updateBuildQuality(World& w, NodePos p) {
    u8 status = static_cast<u8>((w.quality(p) & kQualityPreserved) | 0x78);
    w.setQuality(p, status);

    u32 t = terrainMaskAround(w, p);
    if (t & (kAnyLava | kAnySnow | kAllWater | kAllSwamp)) return;
    if ((t & (kAnyWater | kAnySwamp)) == (kAnyWater | kAnySwamp) && (t & ~(kAnyWater | kAnySwamp)) == 0) return;
    if (t & kAnyNoShipWater) return;

    u16 obj = w.object(p);
    const u8 onlyStatus = status & 0xEF;
    if (isTree(obj)) return w.setQuality(p, onlyStatus);
    if (blockingDecoration(obj) || isGranite(obj) || isField(obj)) return;
    if (isFlagOrBuilding(obj)) return w.setQuality(p, onlyStatus);
    if (isClassDC(obj) || (status & kQualityPreserved) || isClass40(obj) || isClassE4(obj)) return;
    if (w.terrainDown(p) & kTerrainBlockedBit) return w.setQuality(p, onlyStatus);

    // Scan the six neighbours (NE, E, SE, SW, W, NW).
    u8 ring = 0;
    NodePos c = w.neighbour(p, Dir::NorthWest);
    for (int d = 0; d < kDirections; ++d) {
        c = w.neighbour(c, static_cast<Dir>(d));
        u16 o = w.object(c);
        if (isClass40(o) || isGranite(o) || isField(o) || isClassDC(o)) ring |= kRingObstacle;
        if (isTree(o)) ring |= kRingTree;
        if (d == 2 && (w.terrainDown(c) & kTerrainBlockedBit)) ring |= kRingSouthEastBlocked;
        if (isFlagOrBuilding(o)) ring |= kRingFlagOrBuilding;
    }

    u8 q = 0;
    if (!(ring & kRingFlagOrBuilding)) {
        status &= static_cast<u8>(~kQualityNoFlag);
        q = static_cast<u8>(BuildQuality::Flag);
    }
    u8 bits = status & 0xEF;
    if (w.roads(p) == 0) {
        bits &= static_cast<u8>(~0x40);
        if ((t & kAllPlainLand) && !(ring & kRingObstacle)) bits &= static_cast<u8>(~0x08);
        NodePos se = w.neighbour(p, Dir::SouthEast);
        bool seAllowsFlag;
        if (isFlagOrBuilding(w.object(se))) seAllowsFlag = true;  // building's own flag; kind check comes with buildings
        else seAllowsFlag = (w.quality(se) & kQualityNoFlag) == 0;
        if (!(ring & kRingSouthEastBlocked) && seAllowsFlag && !(ring & kRingObstacle)) {
            int a = altitudeOf(w, p);
            int aSe = altitudeOf(w, se);
            if (t & kAllMountain) {
                if (a + 4 > aSe) q = static_cast<u8>(BuildQuality::Mine);
            } else if ((t & kAllBuildable) && a + 2 > aSe && maxSlope(w, p) <= 3) {
                if (ring & kRingTree) {
                    q = static_cast<u8>(BuildQuality::Hut);
                } else {
                    q = static_cast<u8>(BuildQuality::Castle);
                    // Ring at distance 2: walk 12 nodes starting two steps north-west.
                    NodePos r = w.neighbour(w.neighbour(p, Dir::NorthWest), Dir::NorthWest);
                    bool done = false;
                    for (int d = 0; d < kDirections && !done; ++d)
                        for (int k = 0; k < 2; ++k) {
                            if (isClass40(w.object(r))) q = static_cast<u8>(BuildQuality::House);
                            if (std::abs(a - altitudeOf(w, r)) > 2) {
                                q = static_cast<u8>(BuildQuality::Hut);
                                done = true;
                                break;
                            }
                            r = w.neighbour(r, static_cast<Dir>(d));
                        }
                    if (q == static_cast<u8>(BuildQuality::Castle)) {
                        // West, north-west and north-east neighbours must be free of roads and buildings.
                        NodePos n = p;
                        for (Dir d : {Dir::West, Dir::NorthEast, Dir::East}) {
                            n = w.neighbour(n, d);
                            if (w.roads(n) != 0 || isFlagOrBuilding(w.object(n))) {
                                q = static_cast<u8>(BuildQuality::House);
                                break;
                            }
                        }
                    }
                }
            }
        }
    }
    w.setQuality(p, static_cast<u8>(bits | q));
}

void updateBuildQualityAll(World& w) {
    for (int y = 0; y < w.height(); ++y)
        for (int x = 0; x < w.width(); ++x) updateBuildQuality(w, {x, y});
}

}  // namespace s2
