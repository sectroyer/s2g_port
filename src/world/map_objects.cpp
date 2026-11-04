// SPDX-License-Identifier: GPL-3.0-or-later
#include "world/map_objects.h"

namespace s2 {

namespace {

// Object class = (type & 0x3C).
constexpr u8 kClassTree = 0x04;
constexpr u8 kClassDecoration = 0x08;
constexpr u8 kClassGranite = 0x0C;
constexpr u8 kClassField = 0x10;
constexpr u8 kClassLandscape = 0x14;
constexpr u8 kClassSign = 0x18;   // a geologist's sign (kind, size, time left)
constexpr u8 kClassFire = 0x1C;   // a burning building (index bits 0-4: time left)
constexpr u8 kClassAshes = 0x20;  // what is left of it

constexpr int kTreeSprite = 200;         // + species * 15 + sway frame (grown tree)
constexpr int kTreeGrowSprite = 208;     // + species * 15 + stage (growing)
constexpr int kTreeFallSprite = 211;     // + species * 15 + stage (falling)
constexpr int kTreeSpritesPerSpecies = 15;
constexpr int kTreeShadowOffset = 150;
constexpr int kGraniteSprite = 515;      // + kind * 6 + size
constexpr int kFieldSprite = 532;        // + kind * 5 + stage
constexpr int kLandscapeSprite = 500;    // + index
constexpr int kFireSprite = 2500;        // + 8 * size + frame
constexpr int kAshesSprite = 2524;       // + size
constexpr int kShadowOffset = 100;       // granite, fields, landscape objects
constexpr int kDecorationBase = 500;     // map-archive decorations: base + table value

// Archive -1 = map sprites (MAP_<set>_Z.LST); 0..4 = mission sprite set
// MIS<n>BOBS.LST (the game loads the current mission's set).
constexpr s8 kMapArchive = -1;

struct Decoration {
    s8 archive;
    u16 sprite, shadow;
    bool blocksBuilding;
    bool removable;
};

// Decoration index -> sprites, as the original game defines them.
constexpr Decoration kDecorations[] = {
    /* 0x00 */ {-1, 0, 100, false, false},
    /* 0x01 */ {-1, 1, 101, false, false},
    /* 0x02 */ {-1, 2, 102, false, false},
    /* 0x03 */ {-1, 3, 103, false, false},
    /* 0x04 */ {-1, 4, 104, false, true},
    /* 0x05 */ {-1, 5, 105, false, true},
    /* 0x06 */ {-1, 6, 106, false, true},
    /* 0x07 */ {-1, 7, 107, false, true},
    /* 0x08 */ {-1, 8, 108, false, true},
    /* 0x09 */ {-1, 9, 109, false, true},
    /* 0x0A */ {-1, 10, 110, false, true},
    /* 0x0B */ {-1, 11, 111, true, true},
    /* 0x0C */ {-1, 12, 112, false, true},
    /* 0x0D */ {-1, 13, 113, false, true},
    /* 0x0E */ {-1, 14, 114, false, true},
    /* 0x0F */ {-1, 15, 115, false, true},
    /* 0x10 */ {-1, 42, 142, false, true},
    /* 0x11 */ {-1, 43, 143, false, true},
    /* 0x12 */ {-1, 44, 144, false, true},
    /* 0x13 */ {-1, 45, 145, false, true},
    /* 0x14 */ {-1, 46, 146, false, true},
    /* 0x15 */ {0, 0, 1, true, false},
    /* 0x16 */ {-1, 60, 160, true, false},
    /* 0x17 */ {-1, 61, 161, true, false},
    /* 0x18 */ {1, 0, 1, true, false},
    /* 0x19 */ {1, 2, 3, true, false},
    /* 0x1A */ {1, 4, 5, true, false},
    /* 0x1B */ {1, 6, 7, true, false},
    /* 0x1C */ {1, 8, 9, true, false},
    /* 0x1D */ {1, 10, 11, true, false},
    /* 0x1E */ {1, 12, 13, true, false},
    /* 0x1F */ {1, 20, 21, true, false},
    /* 0x20 */ {1, 22, 23, true, false},
    /* 0x21 */ {1, 30, 31, true, false},
    /* 0x22 */ {-1, 50, 150, false, false},
    /* 0x23 */ {-1, 51, 151, false, false},
    /* 0x24 */ {-1, 52, 152, false, false},
    /* 0x25 */ {-1, 53, 153, false, false},
    /* 0x26 */ {-1, 54, 154, false, false},
    /* 0x27 */ {-1, 55, 155, false, false},
    /* 0x28 */ {-1, 56, 156, false, false},
    /* 0x29 */ {-1, 57, 157, false, false},
    /* 0x2A */ {-1, 58, 158, false, false},
    /* 0x2B */ {-1, 59, 159, true, false},
    /* 0x2C */ {2, 0, 1, true, false},
    /* 0x2D */ {2, 2, 3, true, false},
    /* 0x2E */ {2, 4, 5, true, false},
    /* 0x2F */ {2, 6, 7, true, false},
    /* 0x30 */ {2, 8, 9, true, false},
    /* 0x31 */ {3, 0, 1, true, false},
    /* 0x32 */ {4, 0, 1, true, false},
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
            o.removable = index < kDecorationCount && kDecorations[index].removable;
            break;
        case kClassGranite: o.kind = MapObjectKind::Granite; break;
        case kClassField: o.kind = MapObjectKind::Field; break;
        case kClassLandscape: o.kind = MapObjectKind::Landscape; break;
        case kClassSign: o.kind = MapObjectKind::Sign; break;
        case kClassFire: o.kind = MapObjectKind::Fire; break;
        case kClassAshes: o.kind = MapObjectKind::Ashes; break;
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
            if (d.archive == kMapArchive) {
                s.sprite = mapSprite(kDecorationBase + d.sprite);
                s.shadow = mapSprite(kDecorationBase + d.shadow);
            } else {
                s.sprite = {SpriteArchive::Mission, d.sprite, d.archive};
                s.shadow = {SpriteArchive::Mission, d.shadow, d.archive};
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
        case MapObjectKind::Sign: {
            // 680 + 3 * kind + size: iron, gold, coal, granite, water, nothing.
            int signKind = (kind << 1) | (obj.index >> 7), size = (obj.index >> 5) & 3;
            s.sprite = mapSprite(680 + 3 * signKind + size);
            break;
        }
        case MapObjectKind::Fire: s.sprite = mapSprite(kFireSprite + 8 * kind + (animFrame & 7)); break;
        case MapObjectKind::Ashes: s.sprite = mapSprite(kAshesSprite + kind); break;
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
