// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/byte_reader.h"
#include "core/types.h"

#include <array>

namespace s2 {

// Item type codes shared by LST, DAT archives and standalone files.
enum class ItemType : u16 {
    None = 0,
    Sound = 1,
    BitmapRle = 2,
    Font = 3,
    BitmapPlayer = 4,
    Palette = 5,
    BitmapShadow = 7,
    BitmapRaw = 14,
};

const char* itemTypeName(ItemType t);

struct Rgb {
    u8 r = 0, g = 0, b = 0;
    bool operator==(const Rgb&) const = default;
};

struct Palette {
    std::array<Rgb, 256> colors{};
};

// What a decoded pixel stands for.
enum class PixelKind : u8 {
    Transparent = 0,
    Opaque = 1,  // index = palette color
    Player = 2,  // index = shade offset into the player color ramp
    Shadow = 3,  // darken the background
};

// Decoded 8-bit image with per-pixel kind. All bitmap encodings decode to this.
struct Bitmap {
    int width = 0;
    int height = 0;
    int nx = 0;  // hotspot
    int ny = 0;
    Bytes index;  // width * height palette indices / shades
    std::vector<PixelKind> kind;  // width * height
    ItemType source = ItemType::None;  // encoding it was decoded from

    void resize(int w, int h);
    PixelKind kindAt(int x, int y) const { return kind[static_cast<std::size_t>(y * width + x)]; }
    u8 indexAt(int x, int y) const { return index[static_cast<std::size_t>(y * width + x)]; }
};

// Payload readers; the reader must be positioned just after the u16 type.
Bitmap readBitmapRaw(ByteReader& r);
Bitmap readBitmapRle(ByteReader& r);
Bitmap readBitmapPlayer(ByteReader& r);
Bitmap readBitmapShadow(ByteReader& r);
Palette readPaletteItem(ByteReader& r);

// Decodes one player-encoded row (no terminator) of `width` pixels from `data`
// starting at `offset` into row `y` of `out`. Used by bitmaps, fonts and BOBs.
void decodePlayerRow(ByteSpan data, std::size_t offset, int width, Bitmap& out, int y);

}  // namespace s2
