// SPDX-License-Identifier: GPL-3.0-or-later
#include "sim/world.h"

namespace s2 {

World::World(int width, int height, int landscape) : w_(width), h_(height), landscape_(landscape) {
    auto n = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    altitude_.assign(n, 0);
    terrainUp_.assign(n, 0);
    terrainDown_.assign(n, 0);
    roads_.assign(n, 0);
    quality_.assign(n, 0);
    shading_.assign(n, 64);
    owner_.assign(n, 7);
    influence_.assign(n, 0);
    resources_.assign(n, 0);
    seen_.assign(n, 0);
    objects_.assign(n, 0);
}

World::World(const MapFile& map) : World(map.width, map.height, map.landscape) {
    altitude_ = map.layers[MapFile::Altitude];
    terrainUp_ = map.layers[MapFile::TerrainRsu];
    terrainDown_ = map.layers[MapFile::TerrainUsd];
    // Bit 0x80 is a runtime flag; a few map files carry stray copies of it.
    for (u8& t : terrainUp_) t &= 0x7F;
    for (u8& t : terrainDown_) t &= 0x7F;
    roads_ = map.layers[MapFile::Roads];
    quality_ = map.layers[MapFile::BuildQuality];
    shading_ = map.layers[MapFile::Shading];
    resources_ = map.layers[MapFile::Resources];
    resources_.resize(static_cast<std::size_t>(width() * height()), 0);
    const Bytes& idx = map.layers[MapFile::ObjectIndex];
    const Bytes& type = map.layers[MapFile::ObjectType];
    constexpr u8 kHqMarker = 0x80;
    for (std::size_t i = 0; i < objects_.size(); ++i) {
        if (type[i] == kHqMarker) {
            starts_.push_back({idx[i], {static_cast<int>(i % static_cast<std::size_t>(w_)), static_cast<int>(i / static_cast<std::size_t>(w_))}});
            continue;
        }
        objects_[i] = static_cast<u16>(type[i] << 8 | idx[i]);
    }
}

NodePos World::wrap(int x, int y) const { return {((x % w_) + w_) % w_, ((y % h_) + h_) % h_}; }

NodePos World::neighbour(NodePos p, Dir d) const {
    // Odd rows are shifted half a node to the right.
    bool odd = (p.y & 1) != 0;
    int x = p.x, y = p.y;
    switch (d) {
        case Dir::East: ++x; break;
        case Dir::West: --x; break;
        case Dir::SouthEast: x += odd ? 1 : 0, ++y; break;
        case Dir::SouthWest: x -= odd ? 0 : 1, ++y; break;
        case Dir::NorthWest: x -= odd ? 0 : 1, --y; break;
        case Dir::NorthEast: x += odd ? 1 : 0, --y; break;
    }
    return wrap(x, y);
}

std::array<u8, 6> World::trianglesAround(NodePos p) const {
    // Order used by the original classifier: up(NE), down(node), up(node),
    // down(W), up(NW), down(NW).
    NodePos w = neighbour(p, Dir::West);
    NodePos nw = neighbour(w, Dir::NorthEast);
    NodePos ne = neighbour(nw, Dir::East);
    return {terrainUp(ne), terrainDown(p), terrainUp(p), terrainDown(w), terrainUp(nw), terrainDown(nw)};
}

}  // namespace s2
