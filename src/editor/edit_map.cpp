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

// The editor's choices. Terrain: its 16 entries (and mixed meadow, one of
// three meadows at random).
constexpr u8 kTerrains[16] = {2, 4, 3, 0x0F, 1, 0x0B, 0x0C, 0x0D, 0, 8, 9, 0x0A, 0x0E, 0x12, 5, 0x10};
constexpr u8 kMixedMeadow[3] = {8, 9, 0x0A};
constexpr int kTerrainCount[3] = {17, 16, 17};
constexpr u8 kWater = 5;
// Trees per landscape: the species (0xFE pine, birch or oak; 0xFF a palm).
constexpr u8 kTrees[3][11] = {{0, 1, 2, 3, 4, 5, 6, 7, 8, 0xFE, 0xFF}, {1, 0, 5, 7}, {0, 1, 6, 8, 0xFE}};
constexpr int kTreeCount[3] = {11, 4, 5};
// Landscape objects: choice 0 is granite; then per choice nine decorations
// to pick from at random.
constexpr u8 kObjects[3][8][10] = {
    {{5, 6, 5, 6, 6, 6, 5, 6, 6, 6}, {3, 2, 3, 4, 4, 2, 3, 2, 4, 4}, {12, 13, 12, 13, 12, 13, 12, 13, 12, 13},
     {37, 37, 38, 38, 39, 37, 38, 39, 39, 37}, {16, 17, 18, 18, 10, 16, 18, 10, 17, 16}, {14, 15, 19, 20, 20, 14, 15, 19, 20, 14},
     {7, 8, 8, 8, 7, 8, 8, 8, 7, 8}, {0, 1, 0, 0, 34, 0, 1, 34, 1, 34}},
    {{5, 31, 5, 32, 32, 32, 31, 6, 31, 6}, {3, 2, 3, 4, 4, 2, 3, 2, 4, 4}, {24, 29, 25, 30, 26, 25, 27, 26, 28, 24},
     {37, 37, 38, 38, 39, 37, 38, 39, 39, 37}, {16, 17, 18, 18, 10, 16, 18, 10, 17, 16}, {14, 15, 19, 20, 20, 14, 15, 19, 20, 14},
     {7, 33, 8, 33, 7, 33, 7, 8, 7, 8}, {0, 1, 0, 0, 34, 0, 1, 34, 1, 34}},
    {{5, 6, 5, 6, 6, 6, 5, 6, 6, 6}, {3, 2, 3, 4, 4, 2, 3, 2, 4, 4}, {37, 37, 38, 38, 39, 37, 38, 39, 39, 37},
     {7, 8, 8, 8, 7, 8, 8, 8, 7, 8}, {0, 1, 0, 0, 34, 0, 1, 34, 1, 34}}};
constexpr int kObjectCount[3] = {9, 9, 6};
// Mountain resources: gold, iron, coal, granite.
constexpr u8 kResourceKinds[4] = {0x10, 0x08, 0x00, 0x18};
constexpr int kMaxHeight = 60, kMaxStep = 5;

bool isHeadquarters(u16 o) { return (o & 0xC000) == 0x8000; }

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

bool EditMap::editable(NodePos p) const { return p.x >= 5 && p.x <= width() - 5 && p.y >= 5 && p.y <= height() - 5; }

void EditMap::updateQualityAround(NodePos p, int rings) {
    updateQuality(p);
    for (int r = 1; r <= rings; ++r) ring(p, r, [&](NodePos n) { updateQuality(n); });
}

// Quality and shading of the 5x5 nodes around a node.
void EditMap::updateRect(NodePos p, int r) {
    for (int dy = -r; dy <= r; ++dy)
        for (int dx = -r; dx <= r; ++dx) {
            const NodePos n = wrap(p.x + dx, p.y + dy);
            updateQuality(n);
            const NodePos w = neighbour(n, Dir::West), ww = neighbour(w, Dir::West);
            const NodePos sww = neighbour(neighbour(n, Dir::SouthWest), Dir::West), ne = neighbour(n, Dir::NorthEast);
            const int s = 2 * altitude(w) + altitude(ww) + 3 * altitude(sww) - 3 * altitude(ne) - 3 * altitude(n);
            set(MapFile::Shading, n, static_cast<u8>(std::clamp(64 - 3 * s, 0, 128)));
        }
}

void EditMap::setHeight(NodePos p, int h) {
    set(MapFile::Altitude, p, static_cast<u8>((at(MapFile::Altitude, p) & 0x80) | h));
    for (int d = 0; d < kDirections; ++d) {
        const NodePos n = neighbour(p, static_cast<Dir>(d));
        const int hn = altitude(n);
        if (h - hn > kMaxStep) setHeight(n, h - kMaxStep);
        else if (h - hn < -kMaxStep) setHeight(n, h + kMaxStep);
    }
    updateRect(p, 2);
}

void EditMap::changeHeight(NodePos p, int delta) { setHeight(p, std::clamp(altitude(p) + delta, 0, kMaxHeight)); }

void EditMap::paintTerrain(NodePos p, int choice, bool whole) {
    const u8 t = choice >= 16 ? kMixedMeadow[rnd(2)] : kTerrains[std::clamp(choice, 0, 15)];
    auto paint = [&](MapFile::Layer l, NodePos n) { set(l, n, static_cast<u8>((at(l, n) & 0xC0) | t)); };
    const NodePos w = neighbour(p, Dir::West), nw = neighbour(w, Dir::NorthEast), ne = neighbour(nw, Dir::East);
    // The two triangles above the node, or all six around it.
    paint(MapFile::TerrainRsu, ne), paint(MapFile::TerrainUsd, nw);
    if (whole) paint(MapFile::TerrainUsd, p), paint(MapFile::TerrainRsu, p), paint(MapFile::TerrainUsd, w), paint(MapFile::TerrainRsu, nw);
    updateQualityAround(p, 2);
}

void EditMap::placeTree(NodePos p, int choice, bool force) {
    if (object(p) != 0 && !force) return;
    const int l = std::clamp(map_.landscape, 0, 2);
    int species = kTrees[l][std::clamp(choice, 0, kTreeCount[l] - 1)];
    if (species == 0xFE) species = rnd(2);       // pine, birch or oak
    else if (species == 0xFF) species = 3 + rnd(1);  // a palm
    // Grown, at a random frame of its swaying.
    setObject(p, static_cast<u16>(0xC400 | species << 6 | 0x30 | (rnd(7))));
    updateQualityAround(p, 1);
}

void EditMap::placeObject(NodePos p, int choice, bool force) {
    if (object(p) != 0 && !force) return;
    const int l = std::clamp(map_.landscape, 0, 2);
    choice = std::clamp(choice, 0, kObjectCount[l] - 1);
    if (choice == 0) setObject(p, static_cast<u16>((0xCC | rnd(1)) << 8 | (6 - rnd(5))));  // granite, size 1..6
    else setObject(p, static_cast<u16>(0xC800 | kObjects[l][choice - 1][rnd(8)]));
    updateQualityAround(p, 1);
}

void EditMap::removeObject(NodePos p) {
    if (isHeadquarters(object(p))) return;
    setObject(p, 0);
    updateQualityAround(p, 1);
}

void EditMap::placeAnimal(NodePos p, int choice, bool force) {
    if (at(MapFile::Animals, p) != 0 && !force) return;
    set(MapFile::Animals, p, static_cast<u8>(std::clamp(choice, 0, 5) + 1));  // rabbit, fox, stag, deer, duck, sheep
}

void EditMap::changeResource(NodePos p, int choice, bool add) {
    const u32 f = flags(p);
    u8 r = at(MapFile::Resources, p);
    if (f & kAllMountain) r = static_cast<u8>((r & 0x1F) | 0x40);
    else if (f & kAllWater) r |= 0x80;
    else if (f & kAllBuildable) r |= 0x20;
    if (f & kAllMountain) {
        const u8 kind = kResourceKinds[std::clamp(choice, 0, 3)];
        int amount = r & 7;
        if (add) {
            if ((r & 0x18) != kind) r = static_cast<u8>(kind | (r & 0xE0) | 0x40), amount = 1;
            else ++amount;
        } else if (amount > 0) {
            --amount;
        }
        if (amount < 8) r = static_cast<u8>(amount | (r & 0xF8));
    }
    set(MapFile::Resources, p, r);
}

void EditMap::erase(NodePos p) {
    if (isHeadquarters(object(p))) return;
    setObject(p, 0), set(MapFile::Animals, p, 0);
    updateQualityAround(p, 1);
}

void EditMap::placeHeadquarters(NodePos p, int player) {
    if (player < 0 || player >= MapFile::kMaxPlayers || object(p) != 0) return;
    const auto i = static_cast<std::size_t>(player);
    if (map_.hqX[i] != 0xFFFF) {
        const NodePos old{map_.hqX[i], map_.hqY[i]};
        if (object(old) == (0x8000 | player)) setObject(old, 0);
    }
    map_.hqX[i] = p.x, map_.hqY[i] = p.y;
    setObject(p, static_cast<u16>(0x8000 | player));
}

void EditMap::setPlayers(int n) {
    map_.players = std::clamp(n, 1, MapFile::kMaxPlayers);
    for (int i = map_.players; i < MapFile::kMaxPlayers; ++i) {
        const auto k = static_cast<std::size_t>(i);
        if (map_.hqX[k] != 0xFFFF && object({map_.hqX[k], map_.hqY[k]}) == (0x8000 | i)) setObject({map_.hqX[k], map_.hqY[k]}, 0);
        map_.hqX[k] = map_.hqY[k] = 0xFFFF;
    }
}

void EditMap::toolAt(NodePos p, const Brush& b) {
    if (!editable(p)) return;
    if (b.erase) return erase(p);
    switch (b.mode) {
        case Mode::Height: return changeHeight(p, b.reverse ? -1 : 1);
        case Mode::Terrain: return paintTerrain(p, b.choice, b.size > 0);
        case Mode::Trees: return b.reverse ? removeObject(p) : placeTree(p, b.choice, b.force);
        case Mode::Objects: return b.reverse ? removeObject(p) : placeObject(p, b.choice, b.force);
        case Mode::Animals: return b.reverse ? removeAnimal(p) : placeAnimal(p, b.choice, b.force);
        case Mode::Resources: return changeResource(p, b.choice, !b.reverse);
        case Mode::Headquarters: return placeHeadquarters(p, b.choice);
    }
}

void EditMap::apply(NodePos centre, const Brush& b) {
    if (b.mode == Mode::Headquarters && !b.erase) return toolAt(centre, b);
    toolAt(centre, b);
    std::vector<int> rings;
    if (b.mode == Mode::Terrain && !b.erase) {
        // Terrain: size 0 and 1 the node's own triangles, 2 one ring more, 3 rings 1 and 3.
        if (b.size == 2) rings = {1};
        if (b.size == 3) rings = {1, 3};
    } else {
        for (int r = 1; r <= b.size; ++r) rings.push_back(r);
    }
    for (int r : rings) {
        std::vector<NodePos> nodes;
        ring(centre, r, [&](NodePos n) { nodes.push_back(n); });
        for (NodePos n : nodes) toolAt(n, b);
    }
}

int EditMap::terrainChoices(int landscape) { return kTerrainCount[std::clamp(landscape, 0, 2)]; }
int EditMap::treeChoices(int landscape) { return kTreeCount[std::clamp(landscape, 0, 2)]; }
int EditMap::objectChoices(int landscape) { return kObjectCount[std::clamp(landscape, 0, 2)]; }

EditMap EditMap::newWorld(int width, int height, int landscape, int terrainChoice, std::string title, std::string author) {
    MapFile m;
    m.width = std::clamp(width / 16 * 16, 32, 256);
    m.height = std::clamp(height / 16 * 16, 32, 256);
    m.landscape = std::clamp(landscape, 0, 2);
    m.players = 3;
    m.title = std::move(title), m.author = std::move(author);
    for (int i = 0; i < MapFile::kMaxPlayers; ++i) m.hqX[static_cast<std::size_t>(i)] = m.hqY[static_cast<std::size_t>(i)] = 0xFFFF;
    const std::size_t n = static_cast<std::size_t>(m.width * m.height);
    for (auto& l : m.layers) l.assign(n, 0);
    m.layers[MapFile::Unknown9].assign(n, 7);  // nobody's land
    EditMap e(std::move(m));
    const u8 fill = kTerrains[std::clamp(terrainChoice, 0, 15)];
    for (int y = 0; y < e.height(); ++y)
        for (int x = 0; x < e.width(); ++x) {
            const bool inside = x >= 5 && x < e.width() - 4 && y >= 4 && y < e.height() - 4;
            const u8 t = inside ? fill : kWater;
            e.set(MapFile::Altitude, {x, y}, 10);
            e.set(MapFile::TerrainRsu, {x, y}, t), e.set(MapFile::TerrainUsd, {x, y}, t);
        }
    e.computeShading();
    e.updateQualityAll();
    e.updateQualityAll();
    return e;
}

std::vector<EditMap::TestLine> EditMap::test() const {
    std::vector<TestLine> out;
    bool failed = false;
    for (int i = 0; i < map_.players; ++i) {
        const auto k = static_cast<std::size_t>(i);
        if (map_.hqX[k] == 0xFFFF) {
            out.push_back({73, i + 1});
            failed = true;
            continue;
        }
        const NodePos p{map_.hqX[k], map_.hqY[k]};
        if ((at(MapFile::BuildQuality, p) & 7) != 4) {
            out.push_back({74, i + 1});
            failed = true;
            continue;
        }
        for (int j = 0; j < map_.players; ++j) {
            const auto q = static_cast<std::size_t>(j);
            if (j == i || map_.hqX[q] == 0xFFFF) continue;
            int dx = std::abs(map_.hqX[k] - map_.hqX[q]), dy = std::abs(map_.hqY[k] - map_.hqY[q]);
            dx = std::min(dx, width() - dx), dy = std::min(dy, height() - dy);
            if (dx + dy < 10) out.push_back({75, i + 1, j + 1}), failed = true;
        }
    }
    // The mountains' resources, by kind.
    std::array<int, 4> sum{};
    for (int y = 0; y < height(); ++y)
        for (int x = 0; x < width(); ++x) {
            if (!(flags({x, y}) & kAllMountain)) continue;
            const u8 r = at(MapFile::Resources, {x, y});
            for (int k = 0; k < 4; ++k)
                if ((r & 0x18) == kResourceKinds[k]) sum[static_cast<std::size_t>(k)] += r & 7;
        }
    const int total = sum[0] + sum[1] + sum[2] + sum[3];
    if (total > 0) {
        TestLine l{78};
        for (std::size_t k = 0; k < 4; ++k) l.percent[k] = 100 * sum[k] / total;
        out.push_back(l);
    } else {
        out.push_back({79});
    }
    if (!failed) out.push_back({77});
    return out;
}

bool EditMap::testFailed() const {
    for (const TestLine& l : test())
        if (l.text >= 73 && l.text <= 75) return true;
    return false;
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
