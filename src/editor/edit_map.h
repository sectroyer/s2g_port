// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/map.h"
#include "sim/world.h"

#include <array>
#include <random>
#include <string>
#include <vector>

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

    // ---- The tools (the original editor's; each works on one node) ----
    enum class Mode { Height, Terrain, Trees = 3, Resources, Headquarters, Objects, Animals };
    // Nodes within 5 of the map's edge are never edited.
    bool editable(NodePos p) const;
    // Height one step up or down (0..60); neighbours follow so that no step is more than 5.
    void changeHeight(NodePos p, int delta);
    // Terrain choice `choice` (0..15 of the landscape's list, 16 = mixed
    // meadow): the two triangles above the node (`whole` false) or all six.
    void paintTerrain(NodePos p, int choice, bool whole);
    // Trees, granite and decorations, animals: placed on free nodes (or any
    // with `force`), or removed.
    void placeTree(NodePos p, int choice, bool force);
    void placeObject(NodePos p, int choice, bool force);
    void removeObject(NodePos p);
    void placeAnimal(NodePos p, int choice, bool force);
    void removeAnimal(NodePos p) { set(MapFile::Animals, p, 0); }
    // A mountain resource (0 gold, 1 iron, 2 coal, 3 granite) one more or less.
    void changeResource(NodePos p, int choice, bool add);
    // Object and animal gone (not a headquarters).
    void erase(NodePos p);
    // A player's headquarters here (on a node without an object).
    void placeHeadquarters(NodePos p, int player);
    // How many players the map has (1..7): those beyond lose their headquarters.
    void setPlayers(int n);

    // A tool on the node under the pointer with the brush (size 0..3), as
    // the editor applies it every frame while the mouse button is held.
    struct Brush {
        Mode mode = Mode::Height;
        int size = 1;
        int choice = 0;           // terrain, tree, resource, object, animal, player
        bool reverse = false;     // Shift: lower, remove
        bool erase = false;       // Ctrl: object and animal off
        bool force = false;       // Alt: also on occupied nodes
    };
    void apply(NodePos centre, const Brush& b);

    // How many choices a landscape offers per tool.
    static int terrainChoices(int landscape);
    static int treeChoices(int landscape);
    static int objectChoices(int landscape);

    // A new world: size 32..256 (multiples of 16), every node at height 10,
    // a 5-node band of water along the edges and the rest of `terrain`.
    static EditMap newWorld(int width, int height, int landscape, int terrainChoice, std::string title, std::string author);

    // The world test: every player's headquarters placed, on a castle site,
    // at least 10 nodes from the others; the mountains' resources in
    // percent. Texts are the editor's (ONGAME ids).
    struct TestLine {
        int text;            // 73 not placed, 74 invalid position, 75 colliding, 77 O.K., 78 resources, 79 none
        int a = 0, b = 0;    // players (1-based), or the resources' percentages
        std::array<int, 4> percent{};  // gold, iron, coal, granite
    };
    std::vector<TestLine> test() const;
    bool testFailed() const;

private:
    std::size_t idx(NodePos p) const {
        const NodePos q = wrap(p.x, p.y);
        return static_cast<std::size_t>(q.y) * static_cast<std::size_t>(width()) + static_cast<std::size_t>(q.x);
    }
    // The ring at distance r (6 r nodes): r steps north-west, then r steps in each direction.
    template <typename F>
    void ring(NodePos p, int r, F&& f) const;

    void updateQualityAround(NodePos p, int rings);
    void updateRect(NodePos p, int r);
    void setHeight(NodePos p, int h);
    void toolAt(NodePos p, const Brush& b);
    int rnd(int n) { return std::uniform_int_distribution<int>(0, n)(rng_); }  // 0..n

    MapFile map_;
    std::mt19937 rng_{std::random_device{}()};
};

}  // namespace s2
