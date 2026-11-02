#pragma once

#include "core/types.h"

#include <optional>

namespace s2 {

// Static map objects from map layers 4 (index) and 5 (type), resolved to sprite
// indices in the landscape object archive (DATA/MAP0?.LST). See docs/formats/map.md.
struct MapObjectSprite {
    int sprite = -1;  // -1 = nothing to draw
    int shadow = -1;
};

enum class MapObjectKind : u8 { None, Tree, Granite, Decoration, Other };

struct MapObject {
    MapObjectKind kind = MapObjectKind::None;
    int variant = 0;  // tree species / granite kind / decoration id
    int stage = 0;    // tree animation frame / granite size (1..6)
};

MapObject decodeMapObject(u8 index, u8 type);

constexpr int kTreeSpecies = 9;
constexpr int kTreeSwayFrames = 8;

// Sprite for a tree swaying at `frame` (0..7), granite of a size, etc.
MapObjectSprite mapObjectSprite(const MapObject& obj, int animFrame);

}  // namespace s2
