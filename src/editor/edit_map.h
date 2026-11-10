// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/map.h"
#include "sim/world.h"

#include <array>

namespace s2 {

// A map being edited: the map file's layers as they are (the headquarters'
// markers, animals and regions included), with the original editor's rules
// for what it computes itself. See docs/rules/editor.md.
class EditMap {
public:
    explicit EditMap(MapFile map);

    MapFile& file() { return map_; }
    const MapFile& file() const { return map_; }
    int width() const { return map_.width; }
    int height() const { return map_.height; }

    NodePos wrap(int x, int y) const;
    NodePos neighbour(NodePos p, Dir d) const;

    u8 at(MapFile::Layer l, NodePos p) const { return map_.layers[static_cast<std::size_t>(l)][idx(p)]; }
    void set(MapFile::Layer l, NodePos p, u8 v) { map_.layers[static_cast<std::size_t>(l)][idx(p)] = v; }
    int altitude(NodePos p) const { return at(MapFile::Altitude, p) & 0x7F; }
    // type << 8 | index, as the game's object word.
    u16 object(NodePos p) const { return static_cast<u16>(at(MapFile::ObjectType, p) << 8 | at(MapFile::ObjectIndex, p)); }
    void setObject(NodePos p, u16 o) { set(MapFile::ObjectType, p, static_cast<u8>(o >> 8)), set(MapFile::ObjectIndex, p, static_cast<u8>(o)); }
    // The six triangles around a node, in the game's order (see World::trianglesAround).
    std::array<u8, 6> triangles(NodePos p) const;
    // Their terrain classes (terrain_mask bits).
    u32 flags(NodePos p) const;

    // What the editor computes before saving, in its order: trees standing
    // on water, swamp, snow or lava go, building quality (twice, as each node
    // reads its south-east neighbour's), regions, resources.
    void makeMap();
    void updateQuality(NodePos p);
    void updateQualityAll();
    // The regions layer and the header's area records.
    void computeRegions();
    // Ground water and fish from the terrain; the mountains' resources stay.
    void computeResources();
    void computeShading();

private:
    std::size_t idx(NodePos p) const {
        const NodePos q = wrap(p.x, p.y);
        return static_cast<std::size_t>(q.y) * static_cast<std::size_t>(width()) + static_cast<std::size_t>(q.x);
    }
    // The ring at distance r (6 r nodes): r steps north-west, then r steps in each direction.
    template <typename F>
    void ring(NodePos p, int r, F&& f) const;

    MapFile map_;
};

}  // namespace s2
