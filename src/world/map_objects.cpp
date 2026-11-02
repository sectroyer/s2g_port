#include "world/map_objects.h"

namespace s2 {

namespace {

// Object class = (type & 0x3C).
constexpr u8 kClassTree = 0x04;
constexpr u8 kClassDecoration = 0x08;
constexpr u8 kClassGranite = 0x0C;
constexpr u8 kClassField = 0x10;
constexpr u8 kClassLandscape = 0x14;

constexpr int kTreeSprite = 200;         // + species * 15 + sway frame (grown tree)
constexpr int kTreeGrowSprite = 208;     // + species * 15 + stage (growing)
constexpr int kTreeFallSprite = 211;     // + species * 15 + stage (falling)
constexpr int kTreeSpritesPerSpecies = 15;
constexpr int kTreeShadowOffset = 150;
constexpr int kGraniteSprite = 515;      // + kind * 6 + size
constexpr int kFieldSprite = 532;        // + kind * 5 + stage
constexpr int kLandscapeSprite = 500;    // + index
constexpr int kShadowOffset = 100;       // granite, fields, landscape objects
constexpr int kDecorationBase = 500;     // map-archive decorations: base + table value

enum class Archive : u8 { Map, Mission };

struct Decoration {
    Archive archive;
    u16 sprite, shadow;
    bool blocksBuilding;
    bool removable;
};

// Decoration index -> sprites, as the original game defines them.
constexpr Decoration kDecorations[] = {
    /* 0x00 */ {Archive::Map, 0, 100, false, false},
    /* 0x01 */ {Archive::Map, 1, 101, false, false},
    /* 0x02 */ {Archive::Map, 2, 102, false, false},
    /* 0x03 */ {Archive::Map, 3, 103, false, false},
    /* 0x04 */ {Archive::Map, 4, 104, false, true},
    /* 0x05 */ {Archive::Map, 5, 105, false, true},
    /* 0x06 */ {Archive::Map, 6, 106, false, true},
    /* 0x07 */ {Archive::Map, 7, 107, false, true},
    /* 0x08 */ {Archive::Map, 8, 108, false, true},
    /* 0x09 */ {Archive::Map, 9, 109, false, true},
    /* 0x0A */ {Archive::Map, 10, 110, false, true},
    /* 0x0B */ {Archive::Map, 11, 111, true, true},
    /* 0x0C */ {Archive::Map, 12, 112, false, true},
    /* 0x0D */ {Archive::Map, 13, 113, false, true},
    /* 0x0E */ {Archive::Map, 14, 114, false, true},
    /* 0x0F */ {Archive::Map, 15, 115, false, true},
    /* 0x10 */ {Archive::Map, 42, 142, false, true},
    /* 0x11 */ {Archive::Map, 43, 143, false, true},
    /* 0x12 */ {Archive::Map, 44, 144, false, true},
    /* 0x13 */ {Archive::Map, 45, 145, false, true},
    /* 0x14 */ {Archive::Map, 46, 146, false, true},
    /* 0x15 */ {Archive::Mission, 0, 1, true, false},
    /* 0x16 */ {Archive::Map, 60, 160, true, false},
    /* 0x17 */ {Archive::Map, 61, 161, true, false},
    /* 0x18 */ {Archive::Mission, 0, 1, true, false},
    /* 0x19 */ {Archive::Mission, 2, 3, true, false},
    /* 0x1A */ {Archive::Mission, 4, 5, true, false},
    /* 0x1B */ {Archive::Mission, 6, 7, true, false},
    /* 0x1C */ {Archive::Mission, 8, 9, true, false},
    /* 0x1D */ {Archive::Mission, 10, 11, true, false},
    /* 0x1E */ {Archive::Mission, 12, 13, true, false},
    /* 0x1F */ {Archive::Mission, 20, 21, true, false},
    /* 0x20 */ {Archive::Mission, 22, 23, true, false},
    /* 0x21 */ {Archive::Mission, 30, 31, true, false},
    /* 0x22 */ {Archive::Map, 50, 150, false, false},
    /* 0x23 */ {Archive::Map, 51, 151, false, false},
    /* 0x24 */ {Archive::Map, 52, 152, false, false},
    /* 0x25 */ {Archive::Map, 53, 153, false, false},
    /* 0x26 */ {Archive::Map, 54, 154, false, false},
    /* 0x27 */ {Archive::Map, 55, 155, false, false},
    /* 0x28 */ {Archive::Map, 56, 156, false, false},
    /* 0x29 */ {Archive::Map, 57, 157, false, false},
};
constexpr int kDecorationCount = sizeof(kDecorations) / sizeof(kDecorations[0]);

SpriteRef mapSprite(int index) { return {SpriteArchive::Map, index}; }

}  // namespace

MapObject decodeMapObject(u8 index, u8 type) {
    MapObject o;
    o.type = type;
    o.index = index;
    if (type == 0) return o;
    switch (type & 0x3C) {
        case kClassTree: o.kind = MapObjectKind::Tree; break;
        case kClassDecoration:
            o.kind = MapObjectKind::Decoration;
            o.blocksBuilding = index < kDecorationCount && kDecorations[index].blocksBuilding;
            break;
        case kClassGranite: o.kind = MapObjectKind::Granite; break;
        case kClassField: o.kind = MapObjectKind::Field; break;
        case kClassLandscape: o.kind = MapObjectKind::Landscape; break;
        default: o.kind = MapObjectKind::Other; break;
    }
    return o;
}

MapObjectSprite mapObjectSprite(const MapObject& obj, int animFrame) {
    MapObjectSprite s;
    const int kind = obj.type & 3;
    switch (obj.kind) {
        case MapObjectKind::Tree: {
            int species = (kind << 2) | (obj.index >> 6);
            int stage = (obj.index >> 4) & 3;
            int base = species * kTreeSpritesPerSpecies;
            int sprite;
            if (obj.index & 0x08) sprite = kTreeFallSprite + base + stage;
            else if (stage == 3) sprite = kTreeSprite + base + ((obj.index + animFrame) & 7);
            else sprite = kTreeGrowSprite + base + stage;
            s.sprite = mapSprite(sprite);
            s.shadow = mapSprite(sprite + kTreeShadowOffset);
            break;
        }
        case MapObjectKind::Decoration: {
            if (obj.index >= kDecorationCount) break;
            const Decoration& d = kDecorations[obj.index];
            if (d.archive == Archive::Map) {
                s.sprite = mapSprite(kDecorationBase + d.sprite);
                s.shadow = mapSprite(kDecorationBase + d.shadow);
            } else {
                s.sprite = {SpriteArchive::Mission, d.sprite};
                s.shadow = {SpriteArchive::Mission, d.shadow};
            }
            break;
        }
        case MapObjectKind::Granite: {
            int sprite = kGraniteSprite + kind * 6 + (obj.index & 7);
            s.sprite = mapSprite(sprite);
            s.shadow = mapSprite(sprite + kShadowOffset);
            break;
        }
        case MapObjectKind::Field: {
            int sprite = kFieldSprite + kind * 5 + (obj.index & 7);
            s.sprite = mapSprite(sprite);
            s.shadow = mapSprite(sprite + kShadowOffset);
            break;
        }
        case MapObjectKind::Landscape: {
            int sprite = kLandscapeSprite + (obj.index & 0x7F);
            s.sprite = mapSprite(sprite);
            s.shadow = mapSprite(sprite + kShadowOffset);
            break;
        }
        default: break;
    }
    return s;
}

}  // namespace s2
