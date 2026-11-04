// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/archive.h"

#include <cstring>

namespace s2 {

ItemType itemTypeOf(const Item& item) {
    struct V {
        ItemType operator()(std::monostate) const { return ItemType::None; }
        ItemType operator()(const Bitmap& b) const { return b.source; }
        ItemType operator()(const Palette&) const { return ItemType::Palette; }
        ItemType operator()(const Font&) const { return ItemType::Font; }
        ItemType operator()(const Sound&) const { return ItemType::Sound; }
    };
    return std::visit(V{}, item);
}

Font readFont(ByteReader& r) {
    Font f;
    f.dx = r.u8_();
    f.dy = r.u8_();
    for (int c = Font::kFirstChar; c <= Font::kLastChar; ++c) {
        auto t = static_cast<ItemType>(r.u16le());
        if (t == ItemType::None) continue;
        if (t != ItemType::BitmapPlayer) r.fail("unexpected glyph type " + std::to_string(static_cast<int>(t)));
        f.glyphs[static_cast<std::size_t>(c)] = readBitmapPlayer(r);
    }
    return f;
}

Sound readSound(ByteReader& r) {
    u32 length = r.u32le();
    ByteSpan d = r.bytes(length);
    Sound s;
    s.data.assign(d.begin(), d.end());
    auto starts = [&](const char* magic, std::size_t at = 0) {
        std::size_t n = std::strlen(magic);
        return d.size() >= at + n && std::memcmp(d.data() + at, magic, n) == 0;
    };
    if (starts("FORM") && starts("XDIR", 8)) s.kind = Sound::Kind::Xmidi;
    else if (starts("RIFF") && starts("WAVE", 8)) s.kind = Sound::Kind::Wave;
    else if (starts("MThd")) s.kind = Sound::Kind::Midi;
    else s.kind = Sound::Kind::Pcm8;
    return s;
}

Item readItem(ByteReader& r, ItemType type) {
    switch (type) {
        case ItemType::Sound: return readSound(r);
        case ItemType::BitmapRle: return readBitmapRle(r);
        case ItemType::Font: return readFont(r);
        case ItemType::BitmapPlayer: return readBitmapPlayer(r);
        case ItemType::Palette: return readPaletteItem(r);
        case ItemType::BitmapShadow: return readBitmapShadow(r);
        case ItemType::BitmapRaw: return readBitmapRaw(r);
        case ItemType::None: break;
    }
    r.fail("unknown item type " + std::to_string(static_cast<int>(type)));
}

const Bitmap* ItemArchive::bitmap(std::size_t i) const {
    return i < items.size() ? std::get_if<Bitmap>(&items[i]) : nullptr;
}
const Palette* ItemArchive::palette(std::size_t i) const {
    return i < items.size() ? std::get_if<Palette>(&items[i]) : nullptr;
}
const Font* ItemArchive::font(std::size_t i) const {
    return i < items.size() ? std::get_if<Font>(&items[i]) : nullptr;
}
const Sound* ItemArchive::sound(std::size_t i) const {
    return i < items.size() ? std::get_if<Sound>(&items[i]) : nullptr;
}
std::optional<std::size_t> ItemArchive::find(std::string_view name) const {
    for (std::size_t i = 0; i < names.size(); ++i)
        if (names[i] == name) return i;
    return std::nullopt;
}

constexpr u16 kLstMagic = 0x4E20;

bool isLst(ByteSpan data) {
    return data.size() >= 6 && (data[0] | (data[1] << 8)) == kLstMagic;
}

ItemArchive parseLst(ByteSpan data) {
    ByteReader r(data);
    if (r.u16le() != kLstMagic) r.fail("not an LST archive");
    u32 count = r.u32le();
    if (count > 100000) r.fail("implausible LST item count");
    ItemArchive a;
    a.items.resize(count);
    for (u32 i = 0; i < count; ++i) {
        if (r.u16le() == 0) continue;
        auto type = static_cast<ItemType>(r.u16le());
        try {
            a.items[i] = readItem(r, type);
        } catch (const FormatError& e) {
            throw FormatError("LST item " + std::to_string(i) + ": " + e.what());
        }
    }
    if (!r.eof()) r.fail("trailing data after LST items");
    return a;
}

ItemArchive parseIdxDat(ByteSpan idx, ByteSpan dat) {
    ByteReader ri(idx);
    u32 count = ri.u32le();
    if (static_cast<std::size_t>(count) * 28 + 4 != idx.size()) ri.fail("IDX size does not match entry count");
    ItemArchive a;
    a.items.resize(count);
    a.names.resize(count);
    for (u32 i = 0; i < count; ++i) {
        a.names[i] = ri.fixedString(16);
        u32 offset = ri.u32le();
        ri.skip(6);
        auto type = static_cast<ItemType>(ri.u16le());
        ByteReader rd(dat, offset);
        if (static_cast<ItemType>(rd.u16le()) != type) rd.fail("DAT type does not match IDX for " + a.names[i]);
        try {
            a.items[i] = readItem(rd, type);
        } catch (const FormatError& e) {
            throw FormatError("DAT item '" + a.names[i] + "': " + e.what());
        }
    }
    return a;
}

Item parseSingleItem(ByteSpan data) {
    ByteReader r(data);
    auto type = static_cast<ItemType>(r.u16le());
    return readItem(r, type);
}

}  // namespace s2
