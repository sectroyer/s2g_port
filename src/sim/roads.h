// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sim/world.h"

#include <optional>
#include <vector>

namespace s2 {

// A road holds at most this many nodes.
constexpr int kMaxRoadNodes = 100;

// Road types as stored in the road layer (2 bits each).
enum class RoadType : u8 { None = 0, Normal = 1, Donkey = 2, Sea = 3 };

// Road layer byte: bits 0-1 road going E, 2-3 SE, 4-5 SW (each segment is
// stored at its west/north end), bits 6-7 = a road touches this node.
namespace road_bits {
inline int shiftFor(Dir d) { return d == Dir::East ? 0 : d == Dir::SouthEast ? 2 : 4; }
constexpr int kNodeShift = 6;
}  // namespace road_bits

Dir opposite(Dir d);

// Road type of the segment leaving `p` in direction `d` (any of the six).
RoadType roadSegment(const World& w, NodePos p, Dir d);

// Terrain tests on the two triangles flanking direction `d` of node `p`.
bool landStepPossible(const World& w, NodePos p, Dir d);  // either triangle walkable
bool seaStepPossible(const World& w, NodePos p, Dir d);   // both triangles ship water
bool nodeHasWalkableTerrain(const World& w, NodePos p);   // any of the six walkable

// Quality-layer status tests.
bool nodePassable(const World& w, NodePos p);   // bit 0x10 clear
bool flagAllowed(const World& w, NodePos p);    // bit 0x20 clear
bool nodeHasRoad(const World& w, NodePos p);    // bit 0x40 set
// A land road may pass over the node: passable, no road yet, nothing on it
// but a decoration the road clears away (trees, stones, fields, buildings
// and flags block it).
bool roadMayPass(const World& w, NodePos p);

// Breadth-first search for a road route from `from` to `to` over at most
// `maxSteps` steps, through passable nodes without roads (the end node may be
// anything). Returns the directions to walk, or nothing.
std::optional<std::vector<Dir>> findRoadRoute(const World& w, NodePos from, NodePos to, RoadType type, int maxSteps = 20);

// Writes a road of `type` starting at `from` along `steps` into the road layer
// and recomputes the building quality around it.
void placeRoad(World& w, NodePos from, const std::vector<Dir>& steps, RoadType type);

// Places a flag object (id < 0x4000) if the node allows a flag; updates the
// building quality around it. Returns false if no flag is allowed there.
bool placeFlag(World& w, NodePos p, u16 id);

// Recomputes the building quality of a node and its six neighbours, in the
// game's order (done after every road segment).
void updateBuildQualityNeighbourhood(World& w, NodePos p);

// Bit 0x40 of the downward terrain byte: a road on this node runs over
// mountain terrain (drawn with the mountain road strip).
constexpr u8 kTerrainMountainRoad = 0x40;

// Recomputes building quality of every node within `radius` steps of `p`
// (rows top to bottom, as the full-map computation does).
void updateBuildQualityAround(World& w, NodePos p, int radius);

}  // namespace s2
