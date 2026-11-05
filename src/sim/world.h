// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/serialize.h"
#include "formats/map.h"
#include "formats/original_save.h"

#include <array>

namespace s2 {

// Six neighbour directions, in the game's order.
enum class Dir : u8 { East = 0, SouthEast = 1, SouthWest = 2, West = 3, NorthWest = 4, NorthEast = 5 };
constexpr int kDirections = 6;

struct NodePos {
    int x = 0, y = 0;
    bool operator==(const NodePos&) const = default;
    template <typename A>
    void serialize(A& a) {
        io(a, x), io(a, y);
    }
};

// Building quality: what may be placed on a node (low 3 bits of the quality layer).
enum class BuildQuality : u8 { Nothing = 0, Flag = 1, Hut = 2, House = 3, Castle = 4, Mine = 5 };

// The world map as the simulation sees it: one byte (or word) per node in
// several layers, wrapping in both directions. Mirrors the original's layout.
class World {
public:
    explicit World(const MapFile& map);
    // From a saved game of the original (its landscape is kept elsewhere).
    World(const OriginalWorld& save, int landscape);
    World(int width, int height, int landscape);

    int width() const { return w_; }
    int height() const { return h_; }
    int landscape() const { return landscape_; }

    NodePos wrap(int x, int y) const;
    // Distance on the wrapping map, roughly in nodes (the larger of the two
    // axis distances).
    int distance(NodePos a, NodePos b) const {
        int dx = a.x > b.x ? a.x - b.x : b.x - a.x, dy = a.y > b.y ? a.y - b.y : b.y - a.y;
        dx = dx < width() - dx ? dx : width() - dx;
        dy = dy < height() - dy ? dy : height() - dy;
        return dx > dy ? dx : dy;
    }
    NodePos neighbour(NodePos p, Dir d) const;

    u8 altitude(NodePos p) const { return altitude_[idx(p)]; }
    u8 terrainUp(NodePos p) const { return terrainUp_[idx(p)]; }      // raw byte, id = & 0x3F
    u8 terrainDown(NodePos p) const { return terrainDown_[idx(p)]; }  // raw byte, id = & 0x3F
    u8 roads(NodePos p) const { return roads_[idx(p)]; }               // 2 bits per direction: E, SE, SW
    u16 object(NodePos p) const { return objects_[idx(p)]; }           // type << 8 | index
    u8 quality(NodePos p) const { return quality_[idx(p)]; }           // building quality + flag bits
    u8 shading(NodePos p) const { return shading_[idx(p)]; }           // 0..128, 64 = neutral
    u8 owner(NodePos p) const { return owner_[idx(p)]; }               // player 0..6, 7 = nobody
    // A node on the territory's edge (bit 0x80 of the downward terrain byte,
    // set by the border computation): no roads, flags or buildings there.
    bool borderNode(NodePos p) const { return (terrainDown_[idx(p)] & 0x80) != 0; }
    u8 influence(NodePos p) const { return influence_[idx(p)]; }       // bits 0-3 strength, 4-6 border edges
    // Resources (map layer 11): bits 5-7 kind (0x20 water, 0x40 mountain, 0x80 fish),
    // bits 3-4 mountain resource (coal, iron, gold, granite), bits 0-2 amount.
    u8 resources(NodePos p) const { return resources_[idx(p)]; }
    // Fog of war: whether human player 0 or 1 has seen the node (bit 0, bit 1).
    bool seen(NodePos p, int player) const { return player < 2 ? (seen_[idx(p)] >> player) & 1 : true; }
    void setSeen(NodePos p, int player) {
        if (player < 2) seen_[idx(p)] = static_cast<u8>(seen_[idx(p)] | (1 << player));
    }

    void setAltitude(NodePos p, u8 v) { altitude_[idx(p)] = v; }
    void setTerrain(NodePos p, u8 up, u8 down) { terrainUp_[idx(p)] = up, terrainDown_[idx(p)] = down; }
    void setRoads(NodePos p, u8 v) { roads_[idx(p)] = v; }
    void setObject(NodePos p, u16 v) { objects_[idx(p)] = v; }
    void setQuality(NodePos p, u8 v) { quality_[idx(p)] = v; }
    void setOwner(NodePos p, u8 v) { owner_[idx(p)] = v; }
    void setInfluence(NodePos p, u8 v) { influence_[idx(p)] = v; }
    void setResources(NodePos p, u8 v) { resources_[idx(p)] = v; }

    // Player start positions taken from the map's HQ markers (object type 0x80,
    // index = player), which are removed from the object layer.
    struct StartPos {
        template <typename A>
        void serialize(A& a) {
            io(a, player), io(a, pos);
        }
        int player;
        NodePos pos;
    };
    const std::vector<StartPos>& startPositions() const { return starts_; }

    template <typename A>
    void serialize(A& a) {
        io(a, w_), io(a, h_), io(a, landscape_);
        io(a, altitude_), io(a, terrainUp_), io(a, terrainDown_), io(a, roads_), io(a, quality_), io(a, shading_);
        io(a, owner_), io(a, influence_), io(a, resources_), io(a, seen_), io(a, objects_), io(a, starts_);
    }

    // Terrain ids of the six triangles around a node, in the game's order.
    std::array<u8, 6> trianglesAround(NodePos p) const;

private:
    std::size_t idx(NodePos p) const {
        NodePos q = wrap(p.x, p.y);
        return static_cast<std::size_t>(q.y) * static_cast<std::size_t>(w_) + static_cast<std::size_t>(q.x);
    }

    int w_ = 0, h_ = 0, landscape_ = 0;
    Bytes altitude_, terrainUp_, terrainDown_, roads_, quality_, shading_, owner_, influence_, resources_, seen_;
    std::vector<u16> objects_;
    std::vector<StartPos> starts_;
};

}  // namespace s2
