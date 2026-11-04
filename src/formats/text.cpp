// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/text.h"

#include "core/byte_reader.h"

namespace s2 {

constexpr u16 kTextMagic = 0xFDE7;
constexpr std::size_t kTextHeader = 10;

bool isTextArchive(ByteSpan data) {
    return data.size() >= kTextHeader && (data[0] | (data[1] << 8)) == kTextMagic;
}

TextArchive parseTextArchive(ByteSpan data) {
    ByteReader r(data);
    if (r.u16le() != kTextMagic) r.fail("not a text archive");
    u16 count = r.u16le();
    r.u16le();
    u32 size = r.u32le();
    if (size + kTextHeader != data.size()) r.fail("text archive size mismatch");
    TextArchive t;
    t.strings.resize(count);
    for (auto& s : t.strings) {
        u32 off = r.u32le();
        if (off == 0) continue;
        std::size_t p = kTextHeader + off;
        if (p >= data.size()) r.fail("text offset out of range");
        std::size_t e = p;
        while (e < data.size() && data[e] != 0) ++e;
        s = std::string(reinterpret_cast<const char*>(data.data() + p), e - p);
    }
    return t;
}

}  // namespace s2
