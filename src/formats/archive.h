// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/bitmap.h"

#include <array>
#include <optional>
#include <string>
#include <variant>

namespace s2 {

struct Font {
    int dx = 0;  // nominal cell size
    int dy = 0;
    static constexpr int kFirstChar = 32;
    static constexpr int kLastChar = 254;
    std::array<std::optional<Bitmap>, 256> glyphs;  // indexed by character code
};

struct Sound {
    enum class Kind { Pcm8, Xmidi, Wave, Midi, Unknown } kind = Kind::Unknown;
    Bytes data;
};

using Item = std::variant<std::monostate, Bitmap, Palette, Font, Sound>;

ItemType itemTypeOf(const Item& item);

// Reads one item payload (reader positioned after the u16 type).
Item readItem(ByteReader& r, ItemType type);
Font readFont(ByteReader& r);
Sound readSound(ByteReader& r);

// LST archive: slots by index, empty slots are std::monostate.
struct ItemArchive {
    std::vector<Item> items;
    std::vector<std::string> names;  // empty for LST, filled for IDX/DAT

    std::size_t size() const { return items.size(); }
    const Bitmap* bitmap(std::size_t i) const;
    const Palette* palette(std::size_t i) const;
    const Font* font(std::size_t i) const;
    const Sound* sound(std::size_t i) const;
    std::optional<std::size_t> find(std::string_view name) const;
};

bool isLst(ByteSpan data);
ItemArchive parseLst(ByteSpan data);
ItemArchive parseIdxDat(ByteSpan idx, ByteSpan dat);

// Standalone file holding a single item preceded by its u16 type (e.g. FONT14.FNT).
Item parseSingleItem(ByteSpan data);

}  // namespace s2
