#include "world/map_objects.h"

namespace s2 {

namespace {
constexpr u8 kTypeTreeFirst = 0xC4;
constexpr u8 kTypeTreeLast = 0xC6;
constexpr u8 kTypeDecoration = 0xC8;
constexpr u8 kTypeGraniteFirst = 0xCC;
constexpr u8 kTypeGraniteLast = 0xCD;

constexpr int kTreeSpriteBase = 200;
constexpr int kTreeSpritesPerSpecies = 15;
constexpr int kGraniteSpriteBase = 516;
constexpr int kGraniteSizes = 6;
constexpr int kShadowOffset = 150;         // trees: shadow = sprite + 150
constexpr int kGraniteShadowOffset = 50;   // granite: shadow = sprite + 50
constexpr int kDecorShadowOffset = 50;

// Decoration index -> sprite. Ranges matched by sprite content; indices outside
// them (e.g. 0x13, 0x14 seen in maps) are not mapped yet.
int decorationSprite(int index) {
    if (index >= 0x00 && index <= 0x0F) return 500 + index;
    if (index >= 0x22 && index <= 0x29) return 539 + (index - 0x22);
    return -1;
}
}  // namespace

MapObject decodeMapObject(u8 index, u8 type) {
    MapObject o;
    if (type >= kTypeTreeFirst && type <= kTypeTreeLast) {
        o.kind = MapObjectKind::Tree;
        o.variant = ((index >> 6) & 3) + 4 * (type - kTypeTreeFirst);
        o.stage = index & 7;
        if (o.variant >= kTreeSpecies) o.kind = MapObjectKind::Other;
    } else if (type >= kTypeGraniteFirst && type <= kTypeGraniteLast) {
        o.kind = MapObjectKind::Granite;
        o.variant = type - kTypeGraniteFirst;
        o.stage = index;
        if (index < 1 || index > kGraniteSizes) o.kind = MapObjectKind::Other;
    } else if (type == kTypeDecoration) {
        o.kind = MapObjectKind::Decoration;
        o.variant = index;
    } else if (type != 0) {
        o.kind = MapObjectKind::Other;
        o.variant = index;
    }
    return o;
}

MapObjectSprite mapObjectSprite(const MapObject& obj, int animFrame) {
    MapObjectSprite s;
    switch (obj.kind) {
        case MapObjectKind::Tree: {
            int frame = (obj.stage + animFrame) % kTreeSwayFrames;
            s.sprite = kTreeSpriteBase + obj.variant * kTreeSpritesPerSpecies + frame;
            s.shadow = s.sprite + kShadowOffset;
            break;
        }
        case MapObjectKind::Granite:
            s.sprite = kGraniteSpriteBase + obj.variant * kGraniteSizes + (obj.stage - 1);
            s.shadow = s.sprite + kGraniteShadowOffset;
            break;
        case MapObjectKind::Decoration:
            s.sprite = decorationSprite(obj.variant);
            if (s.sprite >= 0) s.shadow = s.sprite + kDecorShadowOffset;
            break;
        default: break;
    }
    return s;
}

}  // namespace s2
