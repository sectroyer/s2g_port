// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/map.h"

#include "core/byte_reader.h"

#include <algorithm>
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
    std::copy_n(data.data() + 10, 20, m.titleField.begin());
    std::copy_n(data.data() + 36, 20, m.authorField.begin());
    m.title = r.fixedString(20);
    r.skip(4);  // width/height, unreliable (see docs)
    m.landscape = r.u8_();
    m.players = r.u8_();
    m.author = r.fixedString(20);
    for (auto& v : m.hqX) v = r.u16le();
    for (auto& v : m.hqY) v = r.u16le();
    m.unknown84 = r.u8_();
    for (auto& v : m.nation) v = r.u8_();
    for (auto& a : m.areas) {
        a.kind = r.u8_();
        a.x = r.u16le();
        a.y = r.u16le();
        a.size = r.u32le();
    }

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

    MapFile::StoredSize stored;
    std::copy_n(data.data() + 30, 4, stored.bytes.begin());
    stored.width = m.width, stored.height = m.height;
    m.sizeField = stored;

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

Bytes writeMap(const MapFile& m) {
    Bytes out;
    auto u8w = [&](unsigned v) { out.push_back(static_cast<u8>(v)); };
    auto u16w = [&](unsigned v) { u8w(v & 0xFF), u8w(v >> 8 & 0xFF); };
    auto u32w = [&](u32 v) { u16w(v & 0xFFFF), u16w(v >> 16); };
    auto text = [&](const std::string& t, const std::array<u8, 20>& stored) {
        std::size_t len = 0;
        while (len < stored.size() && stored[len] != 0) ++len;
        const bool same = t.compare(0, std::string::npos, reinterpret_cast<const char*>(stored.data()), len) == 0 ||
                          (t.size() > 20 && len == 20 && t.compare(0, 20, reinterpret_cast<const char*>(stored.data()), 20) == 0);
        for (std::size_t i = 0; i < 20; ++i) u8w(same ? stored[i] : i < t.size() ? static_cast<u8>(t[i]) : 0);
    };
    out.insert(out.end(), {'W', 'O', 'R', 'L', 'D', '_', 'V', '1', '.', '0'});
    text(m.title, m.titleField);
    if (m.sizeField && m.sizeField->width == m.width && m.sizeField->height == m.height) {
        out.insert(out.end(), m.sizeField->bytes.begin(), m.sizeField->bytes.end());
    } else {
        u16w(static_cast<unsigned>(m.width)), u16w(static_cast<unsigned>(m.height));
        // A title of more than 20 bytes runs on into the size, as the game's own do.
        for (std::size_t i = 20; i < std::min<std::size_t>(m.title.size(), 24); ++i) out[10 + i] = static_cast<u8>(m.title[i]);
        if (m.title.size() > 20 && m.title.size() < 24) out[10 + m.title.size()] = 0;
    }
    u8w(static_cast<unsigned>(m.landscape)), u8w(static_cast<unsigned>(m.players));
    text(m.author, m.authorField);
    for (int v : m.hqX) u16w(static_cast<unsigned>(v));
    for (int v : m.hqY) u16w(static_cast<unsigned>(v));
    u8w(m.unknown84);
    for (int v : m.nation) u8w(static_cast<unsigned>(v));
    for (const auto& a : m.areas) u8w(a.kind), u16w(a.x), u16w(a.y), u32w(a.size);
    u16w(kExtMarker), u32w(0), u16w(static_cast<unsigned>(m.width)), u16w(static_cast<unsigned>(m.height));
    const u32 size = static_cast<u32>(m.width * m.height);
    for (const auto& layer : m.layers) {
        u16w(kLayerMarker), u32w(0), u16w(static_cast<unsigned>(m.width)), u16w(static_cast<unsigned>(m.height)), u16w(1), u32w(size);
        for (u32 i = 0; i < size; ++i) u8w(i < layer.size() ? layer[i] : 0);
    }
    for (const auto& a : m.animals) u8w(a.species), u16w(a.x), u16w(a.y);
    u8w(0xFF);
    return out;
}

}  // namespace s2
