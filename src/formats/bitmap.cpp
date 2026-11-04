// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/bitmap.h"

#include <string>

namespace s2 {

const char* itemTypeName(ItemType t) {
    switch (t) {
        case ItemType::None: return "none";
        case ItemType::Sound: return "sound";
        case ItemType::BitmapRle: return "rle";
        case ItemType::Font: return "font";
        case ItemType::BitmapPlayer: return "player";
        case ItemType::Palette: return "palette";
        case ItemType::BitmapShadow: return "shadow";
        case ItemType::BitmapRaw: return "raw";
    }
    return "unknown";
}

void Bitmap::resize(int w, int h) {
    width = w;
    height = h;
    auto n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    index.assign(n, 0);
    kind.assign(n, PixelKind::Transparent);
}

namespace {

struct BitmapHeader {
    int nx, ny, width, height;
    ByteSpan data;
};

BitmapHeader readHeader(ByteReader& r) {
    BitmapHeader h{};
    h.nx = r.s16le();
    h.ny = r.s16le();
    r.u32le();  // unknown, 0
    h.width = r.u16le();
    h.height = r.u16le();
    r.u16le();  // unknown, 1
    u32 length = r.u32le();
    h.data = r.bytes(length);
    if (static_cast<std::size_t>(h.height) * 2 > h.data.size()) r.fail("bitmap row table exceeds data");
    return h;
}

std::size_t rowOffset(const BitmapHeader& h, int y) {
    std::size_t p = static_cast<std::size_t>(y) * 2;
    return static_cast<std::size_t>(h.data[p] | (h.data[p + 1] << 8));
}

[[noreturn]] void rowFail(int y, const char* what) {
    throw FormatError(std::string("bitmap row ") + std::to_string(y) + ": " + what);
}

class RowCursor {
public:
    RowCursor(ByteSpan data, std::size_t pos, int y) : data_(data), pos_(pos), y_(y) {}
    u8 next() {
        if (pos_ >= data_.size()) rowFail(y_, "row data truncated");
        return data_[pos_++];
    }

private:
    ByteSpan data_;
    std::size_t pos_;
    int y_;
};

void put(Bitmap& b, int x, int y, PixelKind k, u8 idx) {
    if (x >= b.width) rowFail(y, "row overflows width");
    auto i = static_cast<std::size_t>(y * b.width + x);
    b.kind[i] = k;
    b.index[i] = idx;
}

}  // namespace

Bitmap readBitmapRaw(ByteReader& r) {
    r.u16le();  // unknown, 1
    u32 length = r.u32le();
    ByteSpan pixels = r.bytes(length);
    Bitmap b;
    int nx = r.s16le();
    int ny = r.s16le();
    int w = r.u16le();
    int h = r.u16le();
    r.skip(8);
    if (static_cast<std::size_t>(w) * static_cast<std::size_t>(h) != length) r.fail("raw bitmap size mismatch");
    b.resize(w, h);
    b.nx = nx;
    b.ny = ny;
    b.index.assign(pixels.begin(), pixels.end());
    b.kind.assign(length, PixelKind::Opaque);
    b.source = ItemType::BitmapRaw;
    return b;
}

Bitmap readBitmapRle(ByteReader& r) {
    BitmapHeader h = readHeader(r);
    Bitmap b;
    b.source = ItemType::BitmapRle;
    b.resize(h.width, h.height);
    b.nx = h.nx;
    b.ny = h.ny;
    for (int y = 0; y < h.height; ++y) {
        RowCursor c(h.data, rowOffset(h, y), y);
        int x = 0;
        while (x < h.width) {
            int n = c.next();
            for (int i = 0; i < n; ++i) put(b, x++, y, PixelKind::Opaque, c.next());
            x += c.next();
        }
        if (x != h.width) rowFail(y, "rle row length mismatch");
        if (c.next() != 0xFF) rowFail(y, "rle row not terminated");
    }
    return b;
}

void decodePlayerRow(ByteSpan data, std::size_t offset, int width, Bitmap& out, int y) {
    RowCursor c(data, offset, y);
    int x = 0;
    while (x < width) {
        u8 cmd = c.next();
        int n = cmd & 0x3F;
        switch (cmd >> 6) {
            case 0: x += n; break;
            case 1:
                for (int i = 0; i < n; ++i) put(out, x++, y, PixelKind::Opaque, c.next());
                break;
            case 2: {
                u8 shade = c.next();
                for (int i = 0; i < n; ++i) put(out, x++, y, PixelKind::Player, shade);
                break;
            }
            default: {
                u8 px = c.next();
                for (int i = 0; i < n; ++i) put(out, x++, y, PixelKind::Opaque, px);
                break;
            }
        }
    }
    if (x != width) rowFail(y, "player row length mismatch");
}

Bitmap readBitmapPlayer(ByteReader& r) {
    BitmapHeader h = readHeader(r);
    Bitmap b;
    b.source = ItemType::BitmapPlayer;
    b.resize(h.width, h.height);
    b.nx = h.nx;
    b.ny = h.ny;
    for (int y = 0; y < h.height; ++y) decodePlayerRow(h.data, rowOffset(h, y), h.width, b, y);
    return b;
}

Bitmap readBitmapShadow(ByteReader& r) {
    BitmapHeader h = readHeader(r);
    Bitmap b;
    b.source = ItemType::BitmapShadow;
    b.resize(h.width, h.height);
    b.nx = h.nx;
    b.ny = h.ny;
    for (int y = 0; y < h.height; ++y) {
        RowCursor c(h.data, rowOffset(h, y), y);
        int x = 0;
        while (x < h.width) {
            int n = c.next();
            for (int i = 0; i < n; ++i) put(b, x++, y, PixelKind::Shadow, 0);
            x += c.next();
        }
        if (x != h.width) rowFail(y, "shadow row length mismatch");
        if (c.next() != 0xFF) rowFail(y, "shadow row not terminated");
    }
    return b;
}

Palette readPaletteItem(ByteReader& r) {
    r.u16le();  // unknown, 0x0100
    Palette p;
    for (auto& c : p.colors) {
        c.r = r.u8_();
        c.g = r.u8_();
        c.b = r.u8_();
    }
    return p;
}

}  // namespace s2
