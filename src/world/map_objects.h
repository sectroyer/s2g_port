// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

namespace s2 {

// Static map objects from map layers 4 (index) and 5 (type). The game keeps
// them as one 16-bit value (type << 8 | index); bits 2..5 of the type select
// the class. See docs/formats/terrain.md.
enum class MapObjectKind : u8 { None, Tree, Decoration, Granite, Field, Landscape, Sign, Fire, Ashes, Other };

struct MapObject {
    MapObjectKind kind = MapObjectKind::None;
    u8 type = 0;
    u8 index = 0;
    bool blocksBuilding = false;  // decorations only
    bool removable = false;       // decorations only: cleared when a road is built over it
};

MapObject decodeMapObject(u8 index, u8 type);

// Which sprite archive a sprite index refers to.
enum class SpriteArchive : u8 { None, Map, Mission };

struct SpriteRef {
    SpriteArchive archive = SpriteArchive::None;
    int index = -1;
    int missionSet = -1;  // MIS<n>BOBS.LST for SpriteArchive::Mission
};

struct MapObjectSprite {
    SpriteRef sprite;
    SpriteRef shadow;
};

// Sprite and shadow for an object; `animFrame` drives tree swaying (0..7).
MapObjectSprite mapObjectSprite(const MapObject& obj, int animFrame);

}  // namespace s2
