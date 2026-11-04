// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/map.h"

#include "core/byte_reader.h"

#include <cstring>

namespace s2 {

namespace {
constexpr std::size_t kExtHeaderOffset = 2342;
constexpr std::size_t kLayersOffset = 2352;
constexpr u16 kExtMarker = 0x2711;
constexpr u16 kLayerMarker = 0x2710;
}  // namespace

MapFile parseMap(ByteSpan data) {
    ByteReader r(data);
    if (data.size() < kLayersOffset || std::memcmp(data.data(), "WORLD_V1.0", 10) != 0)
        r.fail("not a WORLD_V1.0 map");
    MapFile m;
    r.seek(10);
    m.title = r.fixedString(20);
    r.skip(4);  // width/height, unreliable (see docs)
    m.landscape = r.u8_();
    m.players = r.u8_();
    m.author = r.fixedString(20);
    for (auto& v : m.hqX) v = r.u16le();
    for (auto& v : m.hqY) v = r.u16le();
    r.u8_();
    for (auto& v : m.nation) v = r.u8_();

    r.seek(kExtHeaderOffset);
    if (r.u16le() != kExtMarker) r.fail("map: missing extended header");
    r.u32le();
    m.width = r.u16le();
    m.height = r.u16le();
    if (m.width == 0 || m.height == 0) r.fail("map: zero dimensions");
    // A long title may run into the width field; cut it at the first NUL there.
    if (m.title.size() == 20) {
        std::size_t extra = 0;
        while (extra < 4 && data[30 + extra] != 0) ++extra;
        m.title.append(reinterpret_cast<const char*>(data.data() + 30), extra);
    }

    const std::size_t size = static_cast<std::size_t>(m.width) * static_cast<std::size_t>(m.height);
    r.seek(kLayersOffset);
    for (auto& layer : m.layers) {
        if (r.u16le() != kLayerMarker) r.fail("map: missing layer marker");
        r.u32le();
        if (r.u16le() != m.width || r.u16le() != m.height) r.fail("map: layer dimensions differ");
        r.u16le();
        if (r.u32le() != size) r.fail("map: layer size mismatch");
        ByteSpan d = r.bytes(size);
        layer.assign(d.begin(), d.end());
    }
    while (!r.eof()) {
        u8 species = r.u8_();
        if (species == 0xFF) break;
        MapFile::Animal a;
        a.species = species;
        a.x = r.u16le();
        a.y = r.u16le();
        m.animals.push_back(a);
    }
    return m;
}

}  // namespace s2
