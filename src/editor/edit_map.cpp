// SPDX-License-Identifier: GPL-3.0-or-later
#include "editor/edit_map.h"

#include "sim/build_quality.h"
#include "world/map_objects.h"
#include "world/terrain.h"

#include <algorithm>
#include <cstdlib>
#include <deque>

namespace s2 {

namespace {

using namespace terrain_mask;

bool isTree(u16 o) { return (o & 0xFC00) == 0xC400; }
bool isGranite(u16 o) { return (o & 0xFC00) == 0xCC00; }

// Whether settlers may walk on a terrain (its group): not water, "none" or
// water without ships.
bool walkable(u8 terrain) {
    const int g = terrainInfo(terrain).group;
    return g != 7 && g != 12 && g != 13;
}

// The classes that make land for the regions: any or all meadow, mountain or desert.
constexpr u32 kLandClasses = 0x3F300;

}  // namespace

EditMap::EditMap(MapFile map) : map_(std::move(map)) {
    const std::size_t n = static_cast<std::size_t>(width()) * static_cast<std::size_t>(height());
    for (auto& l : map_.layers) l.resize(n);
}

NodePos EditMap::wrap(int x, int y) const {
    const int w = width(), h = height();
    return {((x % w) + w) % w, ((y % h) + h) % h};
}

NodePos EditMap::neighbour(NodePos p, Dir d) const {
    const bool odd = (p.y & 1) != 0;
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

std::array<u8, 6> EditMap::triangles(NodePos p) const {
    const NodePos w = neighbour(p, Dir::West), nw = neighbour(w, Dir::NorthEast), ne = neighbour(nw, Dir::East);
    return {at(MapFile::TerrainRsu, ne), at(MapFile::TerrainUsd, p), at(MapFile::TerrainRsu, p),
            at(MapFile::TerrainUsd, w), at(MapFile::TerrainRsu, nw), at(MapFile::TerrainUsd, nw)};
}

u32 EditMap::flags(NodePos p) const { return terrainMaskOf(triangles(p)); }

template <typename F>
void EditMap::ring(NodePos p, int r, F&& f) const {
    NodePos c = p;
    for (int k = 0; k < r; ++k) c = neighbour(c, Dir::NorthWest);
    for (int d = 0; d < kDirections; ++d)
        for (int k = 0; k < r; ++k) {
            c = neighbour(c, static_cast<Dir>(d));
            f(c);
        }
}

void EditMap::updateQuality(NodePos p) {
    const u8 hi = at(MapFile::BuildQuality, p) & 0x80;
    u8 b = static_cast<u8>(hi | 0x78);
    set(MapFile::BuildQuality, p, b);
    // The harbour mark (bit 0x40 of the upward triangle) is cleared; this
    // editor never sets it again.
    set(MapFile::TerrainRsu, p, at(MapFile::TerrainRsu, p) & 0xBF);
    const u32 f = flags(p);
    // Only the mountains keep a resource here; computeResources() does the rest.
    set(MapFile::Resources, p, (f & kAllMountain) ? static_cast<u8>((at(MapFile::Resources, p) & 0x1F) | 0x40) : 0);
    auto store = [&](u8 v) { set(MapFile::BuildQuality, p, v); };
    if (f & (kAnyLava | kAnySnow | kAllWater | kAllSwamp)) return store(b);
    if ((f & (kAnyWater | kAnySwamp)) == (kAnyWater | kAnySwamp) && !(f & ~(kAnyWater | kAnySwamp))) return store(b);
    if (f & kAnyNoShipWater) return store(b);
    const u16 o = object(p);
    const u16 c = o & 0xFC00;
    if (c == 0xC400) return store(b & 0xEF);
    if (c == 0xC800 && decodeMapObject(static_cast<u8>(o & 0xFF), static_cast<u8>(o >> 8)).blocksBuilding) return store(b);
    if (c == 0xCC00 || (b & 0x80) || c == 0xE400) return store(b);
    // The six neighbours: granite, trees, and the south-east one's blocked mark.
    u8 cl = 0;
    {
        NodePos n = neighbour(p, Dir::NorthWest);
        for (int d = 0; d < kDirections; ++d) {
            n = neighbour(n, static_cast<Dir>(d));
            const u16 no = object(n);
            if (isGranite(no)) cl |= 2;
            if (isTree(no)) cl |= 8;
            if (d == 2 && (at(MapFile::TerrainUsd, n) & 0x80)) cl |= 4;
        }
    }
    b = static_cast<u8>(hi | 0x08);
    if ((f & kAllPlainLand) && !(cl & 2)) b = hi;
    const NodePos se = neighbour(p, Dir::SouthEast);
    const int h = altitude(p), hse = altitude(se);
    if ((cl & 4) || (at(MapFile::BuildQuality, se) & 0x20) || (cl & 2)) return store(b | 1);
    if (f & kAllMountain) return store(static_cast<u8>(b | (h + 4 > hse ? 5 : 1)));
    if (!(f & kAllBuildable)) return store(b | 1);
    if (h + 2 <= hse) return store(b | 1);
    for (int d = 0; d < kDirections; ++d)
        if (std::abs(h - altitude(neighbour(p, static_cast<Dir>(d)))) > 3) return store(b | 1);
    if (cl & 8) return store(b | 2);
    u8 v = 4;
    bool done = false;
    ring(p, 2, [&](NodePos n) {
        if (done) return;
        if ((object(n) & 0xC000) == 0x4000) v = 3;
        if (std::abs(h - altitude(n)) > 2) v = 2, done = true;
    });
    store(b | v);
}

void EditMap::updateQualityAll() {
    for (int y = 0; y < height(); ++y)
        for (int x = 0; x < width(); ++x) updateQuality({x, y});
}

void EditMap::computeRegions() {
    for (auto& a : map_.areas) a.kind = 0;
    auto& regions = map_.layers[MapFile::Unknown13];
    std::fill(regions.begin(), regions.end(), u8{255});
    u8 index = 0;
    std::deque<NodePos> queue;
    for (int y = 0; y < height(); ++y)
        for (int x = 0; x < width(); ++x) {
            const NodePos seed{x, y};
            if (at(MapFile::Unknown13, seed) != 255) continue;
            const u32 f = flags(seed);
            u8 kind = 0;
            if (f & kAllWater) kind = 2;
            else if (f & kLandClasses) kind = 1;
            else {
                set(MapFile::Unknown13, seed, 254);
                continue;
            }
            // Water spreads over water; land over land it can walk to.
            u32 count = 0;
            set(MapFile::Unknown13, seed, index);
            queue.push_back(seed);
            while (!queue.empty()) {
                const NodePos c = queue.front();
                queue.pop_front();
                ++count;
                const auto t = triangles(c);
                for (int d = 0; d < kDirections; ++d) {
                    const NodePos n = neighbour(c, static_cast<Dir>(d));
                    if (at(MapFile::Unknown13, n) != 255) continue;
                    const u32 nf = flags(n);
                    const bool ok = kind == 2 ? (nf & kAllWater) != 0
                                              : (nf & kLandClasses) && (walkable(t[static_cast<std::size_t>(d)]) || walkable(t[static_cast<std::size_t>((d + 1) % 6)]));
                    if (!ok) continue;
                    set(MapFile::Unknown13, n, index);
                    queue.push_back(n);
                }
            }
            if (index < MapFile::kAreas) {
                MapFile::Area& a = map_.areas[index];
                a.kind = kind, a.x = static_cast<u16>(x), a.y = static_cast<u16>(y), a.size = count;
            }
            ++index;
        }
}

void EditMap::computeResources() {
    for (int pass = 0; pass < 2; ++pass)
        for (int y = 0; y < height(); ++y)
            for (int x = 0; x < width(); ++x) {
                const NodePos p{x, y};
                const u32 f = flags(p);
                u8 r = 0;
                if (f & kAllMountain) {
                    r = static_cast<u8>((at(MapFile::Resources, p) & 0x1F) | 0x40);
                } else if (f & kAllBuildable) {
                    // Ground water where the land around is mostly dry land.
                    int score = 0;
                    for (int k = 1; k <= 3; ++k)
                        ring(p, k, [&](NodePos n) {
                            const u32 nf = flags(n);
                            if (nf & kAllBuildable) score += 1;
                            else if (nf & (kAnyWater | kAllWater | kAllSwamp)) score += 10;
                        });
                    r = score > 24 ? 0x21 : 0x20;
                } else if ((f & kAllDesert) && pass == 0) {
                    r = 0xE0;
                } else if (f & kAllWater) {
                    if (pass == 0) r = at(MapFile::Resources, p);
                    else {
                        // Fish along the shores.
                        bool shore = false;
                        for (int d = 0; d < kDirections; ++d)
                            if (!(flags(neighbour(p, static_cast<Dir>(d))) & (kAllWater | kAnyNoShipWater))) shore = true;
                        r = shore ? 0x87 : 0;
                    }
                }
                set(MapFile::Resources, p, r);
            }
}

void EditMap::computeShading() {
    for (int y = 0; y < height(); ++y)
        for (int x = 0; x < width(); ++x) {
            const NodePos p{x, y};
            const NodePos w = neighbour(p, Dir::West), ww = neighbour(w, Dir::West);
            const NodePos sww = neighbour(neighbour(p, Dir::SouthWest), Dir::West);
            const NodePos ne = neighbour(p, Dir::NorthEast);
            const int s = 2 * altitude(w) + altitude(ww) + 3 * altitude(sww) - 3 * altitude(ne) - 3 * altitude(p);
            set(MapFile::Shading, p, static_cast<u8>(std::clamp(64 - 3 * s, 0, 128)));
        }
}

void EditMap::makeMap() {
    // Trees do not stay on water, swamp, snow or lava.
    for (int y = 0; y < height(); ++y)
        for (int x = 0; x < width(); ++x) {
            const NodePos p{x, y};
            if (isTree(object(p)) && (flags(p) & (kAllWater | kAllSwamp | kAllSnow | kAllLava))) setObject(p, 0);
        }
    updateQualityAll();
    updateQualityAll();
    computeRegions();
    computeResources();
}

}  // namespace s2
