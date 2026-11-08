// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/original_save.h"

#include "core/byte_reader.h"

#include <algorithm>
#include <stdexcept>
#include <string>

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
    // Eight players of 8 bytes: u16 active, nation, kind, leader, ...
    for (std::size_t i = 0; i < c.players.size(); ++i) {
        r.seek(0x6D + 8 * i);
        OriginalControl::Player& p = c.players[i];
        p.active = r.u16le() != 0;
        p.nation = r.u8_();
        p.kind = r.u8_();
        p.leader = r.u8_();
        if (p.leader > 11) p.leader = -1;
    }
    return c;
}

namespace {

constexpr u16 kMemoryBlockClass = 1;

// A generic record table as the game saves it: seven u32 (capacity, maximum,
// growth step, record size, used count, free search start, highest used
// index), then a memory-block object with every record, used or not.
struct RawTable {
    u32 capacity = 0, recordSize = 0;
    ByteSpan data;
    ByteSpan record(u32 i) const { return data.subspan(i * recordSize, recordSize); }
};

RawTable readTable(ByteReader& r) {
    RawTable t;
    t.capacity = r.u32le();
    r.u32le(), r.u32le();
    t.recordSize = r.u32le();
    r.u32le(), r.u32le(), r.u32le();
    if (r.u16le() != kMemoryBlockClass) r.fail("saved game: unknown table storage");
    const u32 n = r.u32le();
    if (t.recordSize == 0 || n != t.capacity * t.recordSize) r.fail("saved game: table of the wrong size");
    t.data = r.bytes(n);
    return t;
}

u16 word(ByteSpan b, std::size_t at) { return static_cast<u16>(b[at] | b[at + 1] << 8); }

template <typename Used>
OriginalTransport::Table keep(const RawTable& t, Used used) {
    OriginalTransport::Table out;
    out.recordSize = t.recordSize;
    for (u32 i = 0; i < t.capacity; ++i)
        if (ByteSpan rec = t.record(i); used(rec)) out.records.emplace_back(static_cast<u16>(i), Bytes(rec.begin(), rec.end()));
    return out;
}

}  // namespace

OriginalTransport parseOriginalTransport(ByteSpan data) {
    ByteReader r(data);
    if (r.u16le() != OriginalTransport::kClassId) r.fail("not a saved game's transport file");
    OriginalTransport t;
    t.width = r.u16le();
    t.height = r.u16le();
    r.u16le(), r.u16le();  // flag and road table sizes, given again below

    const u16 flagCount = r.u16le();
    r.u16le(), r.u16le(), r.u16le();
    for (u16 i = 0; i < flagCount; ++i) {
        if (!r.u16le()) continue;
        ByteSpan b = r.bytes(36);
        OriginalTransport::Flag f;
        f.index = i;
        f.x = word(b, 2), f.y = word(b, 4);
        for (int d = 0; d < 6; ++d) f.neighbour[d] = word(b, 6 + 2 * d), f.road[d] = word(b, 18 + 2 * d);
        f.firstWare = word(b, 30);
        f.owner = b[33];
        t.flags.push_back(f);
    }

    const u16 roadCount = r.u16le();
    r.u16le(), r.u16le(), r.u16le();
    for (u16 i = 0; i < roadCount; ++i) {
        if (!r.u16le()) continue;
        OriginalTransport::Road road;
        road.index = i;
        r.u8_();
        road.state = r.u8_();
        road.startFlag = r.u16le();
        road.endFlag = r.u16le();
        road.type = r.u8_();
        road.b7 = r.u8_();
        road.w8 = r.u16le();
        road.traffic = r.u16le();
        const u16 n = r.u16le();
        for (u16 k = 0; k < n; ++k) {
            const int x = r.u16le(), y = r.u16le();
            road.nodes.push_back({x, y});
        }
        t.roads.push_back(std::move(road));
    }

    t.wares = keep(readTable(r), [](ByteSpan b) { return b[1] != 0xFF; });
    t.figures = keep(readTable(r), [](ByteSpan b) { return b[0] != 0; });
    t.requests = keep(readTable(r), [](ByteSpan b) { return word(b, 0) != 0xFFFF; });

    t.claimCounter = r.u16le();
    const RawTable buildings = readTable(r);
    if (buildings.recordSize != 28) r.fail("saved game: unexpected building records");
    for (u32 i = 0; i < buildings.capacity; ++i) {
        ByteSpan b = buildings.record(i);
        if (b[0] == 0xFF) continue;
        OriginalTransport::Building bl;
        bl.index = static_cast<u16>(i);
        bl.type = b[0];
        bl.flag = word(b, 1);
        bl.owner = b[3];
        bl.status = word(b, 7);
        std::copy(b.begin(), b.end(), bl.raw.begin());
        t.buildings.push_back(bl);
    }

    const RawTable stores = readTable(r);
    if (stores.recordSize != 141) r.fail("saved game: unexpected storehouse records");
    for (u32 i = 0; i < stores.capacity; ++i) {
        ByteSpan b = stores.record(i);
        if (word(b, 138) == 0xFFFF) continue;
        OriginalTransport::Store st;
        st.building = word(b, 138);
        for (std::size_t k = 0; k < st.wares.size(); ++k) st.wares[k] = word(b, 2 * k);
        for (std::size_t k = 0; k < st.people.size(); ++k) st.people[k] = word(b, 62 + 2 * k);
        t.stores.push_back(st);
    }

    readTable(r);  // harbours / expeditions
    readTable(r);  // (not known yet)
    const RawTable military = readTable(r);
    if (military.recordSize != 13) r.fail("saved game: unexpected military records");
    for (u32 i = 0; i < military.capacity; ++i) {
        ByteSpan b = military.record(i);
        if (word(b, 0) == 0xFFFF) continue;
        OriginalTransport::Military m;
        m.building = word(b, 0);
        m.zone = b[2], m.owner = b[4], m.coming = b[5], m.present = b[6], m.capacity = b[12];
        for (int k = 0; k < 5; ++k) m.ranks[k] = b[7 + k];
        t.military.push_back(m);
    }
    readTable(r);  // routes
    const u8 economyCount = r.u8_();
    for (u8 i = 0; i < economyCount; ++i) {
        ByteSpan b = r.bytes(1116);
        t.economy.emplace_back(b.begin(), b.end());
    }
    readTable(r), readTable(r), readTable(r);  // fights, ships, figures at nodes
    constexpr std::size_t kPlayerBlock = 10053, kMilitaryAt = 9974;
    for (std::size_t p = 0; p < 8; ++p) {
        ByteSpan b = r.bytes(kPlayerBlock);
        std::copy_n(b.begin() + kMilitaryAt, 7, t.militarySettings[p].begin());
        t.playerBlocks[p].assign(b.begin(), b.end());
    }
    // The rest (catapult stones, the step counter) is not used yet.
    return t;
}

OriginalSave parseOriginalSave(ByteSpan world, ByteSpan control, ByteSpan transport) {
    OriginalSave s{parseOriginalWorld(world), parseOriginalControl(control), parseOriginalTransport(transport), {}};
    if (s.transport.width != s.world.width || s.transport.height != s.world.height)
        throw std::runtime_error("saved game: the files do not belong together");
    return s;
}

MapFile mapFileOf(const OriginalSave& save) {
    MapFile m;
    m.title = "Saved game";
    m.width = save.world.width;
    m.height = save.world.height;
    m.landscape = save.control.landscape;
    for (std::size_t i = 0; i < m.nation.size(); ++i) m.nation[i] = save.control.players[i].nation & 3;
    m.hqX.fill(0xFFFF), m.hqY.fill(0xFFFF);
    const std::size_t n = static_cast<std::size_t>(m.width) * static_cast<std::size_t>(m.height);
    for (Bytes& l : m.layers) l.assign(n, 0);
    using W = OriginalWorld;
    auto take = [&](MapFile::Layer to, W::Layer from) { m.layers[static_cast<std::size_t>(to)] = save.world.layers[static_cast<std::size_t>(from)]; };
    take(MapFile::Altitude, W::Altitude);
    take(MapFile::TerrainRsu, W::TerrainUp);
    take(MapFile::TerrainUsd, W::TerrainDown);
    take(MapFile::BuildQuality, W::BuildQuality);
    take(MapFile::Resources, W::Resources);
    take(MapFile::Shading, W::Shading);
    for (u8& t : m.layers[MapFile::TerrainRsu]) t &= 0x7F;
    for (u8& t : m.layers[MapFile::TerrainUsd]) t &= 0x7F;
    for (const auto& p : save.control.players) m.players += p.active;
    return m;
}

// MAILS: a u32 counter, then per player (8) a u8 "has a post"; with it a
// u32 count and that many 28-byte letters.
std::vector<OriginalLetter> parseOriginalMails(ByteSpan d) {
    std::vector<OriginalLetter> out;
    std::size_t pos = 4;
    auto u16at = [&](std::size_t o) { return static_cast<int>(d[o] | d[o + 1] << 8); };
    auto u32at = [&](std::size_t o) { return static_cast<u32>(d[o] | d[o + 1] << 8 | d[o + 2] << 16 | static_cast<u32>(d[o + 3]) << 24); };
    for (int p = 0; p < 8 && pos < d.size(); ++p) {
        if (!d[pos++]) continue;
        if (pos + 4 > d.size()) break;
        const u32 n = u32at(pos);
        pos += 4;
        for (u32 i = 0; i < n && pos + 28 <= d.size(); ++i, pos += 28) {
            OriginalLetter l;
            l.player = p;
            l.category = d[pos];
            l.kind = d[pos + 1];
            l.time = u32at(pos + 3);
            const int x = u16at(pos + 11), y = u16at(pos + 13);
            if (x != 0xFFFF && y != 0xFFFF) l.x = x, l.y = y;
            const int t = u16at(pos + 18);
            l.buildingType = t == 0xFFFF ? -1 : t;
            l.extra = u32at(pos + 20);
            out.push_back(l);
        }
    }
    return out;
}

}  // namespace s2
