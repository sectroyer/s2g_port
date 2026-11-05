// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/original_save.h"

#include "core/byte_reader.h"

namespace s2 {

Bytes unpackSaveLayer(ByteSpan packed) {
    Bytes out;
    if (packed.empty()) return out;
    const u8 esc = packed[0];
    std::size_t i = 1;
    while (i < packed.size()) {
        if (packed[i] != esc) {
            out.push_back(packed[i++]);
            continue;
        }
        if (i + 1 >= packed.size()) break;
        const u8 count = packed[i + 1];
        if (count >= 4) {
            if (i + 2 >= packed.size()) break;
            out.insert(out.end(), count, packed[i + 2]);
            i += 3;
        } else {
            out.push_back(esc);
            i += 2;
        }
    }
    return out;
}

OriginalWorld parseOriginalWorld(ByteSpan data) {
    ByteReader r(data);
    if (r.u16le() != OriginalWorld::kClassId) r.fail("not a saved world");
    if (r.u32le() != 0xFFFFFFFFu) r.fail("saved world: unknown layout");
    OriginalWorld w;
    r.u16le(), r.u16le();  // origin, always 0, 0
    w.width = r.u16le();
    w.height = r.u16le();
    if (w.width <= 0 || w.height <= 0) r.fail("saved world: zero dimensions");
    const std::size_t n = static_cast<std::size_t>(w.width) * static_cast<std::size_t>(w.height);
    for (int i = 0; i < OriginalWorld::kLayers; ++i) {
        Bytes& layer = w.layers[static_cast<std::size_t>(i)];
        if (i == OriginalWorld::Scratch) {
            layer.assign(n, 0);
            continue;
        }
        const u32 size = r.u32le();
        ByteSpan raw = r.bytes(size);
        layer = size == n ? Bytes(raw.begin(), raw.end()) : unpackSaveLayer(raw);
        if (layer.size() != n) r.fail("saved world: layer " + std::to_string(i) + " has the wrong size");
    }
    return w;
}

OriginalControl parseOriginalControl(ByteSpan data) {
    ByteReader r(data);
    if (data.size() != OriginalControl::kSize) r.fail("not a saved game's control block");
    OriginalControl c;
    c.time = r.u32le();
    r.seek(0x20);
    c.landscape = r.u8_();
    if (c.landscape > 2) r.fail("saved game: unknown landscape");
    return c;
}

}  // namespace s2
