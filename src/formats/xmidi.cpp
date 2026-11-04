// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/xmidi.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace s2 {

namespace {

u32 be32(ByteSpan d, std::size_t o) {
    return static_cast<u32>(d[o]) << 24 | static_cast<u32>(d[o + 1]) << 16 | static_cast<u32>(d[o + 2]) << 8 | d[o + 3];
}
bool tagAt(ByteSpan d, std::size_t o, std::string_view t) {
    return o + 4 <= d.size() && std::equal(t.begin(), t.end(), d.begin() + static_cast<std::ptrdiff_t>(o));
}

struct Event {
    u32 time;
    int order;  // note-offs before other events at the same time
    Bytes bytes;
};

u32 readVlq(ByteSpan d, std::size_t& p) {
    u32 v = 0;
    for (int i = 0; i < 4 && p < d.size(); ++i) {
        u8 b = d[p++];
        v = v << 7 | (b & 0x7F);
        if (!(b & 0x80)) break;
    }
    return v;
}

void writeVlq(Bytes& out, u32 v) {
    u8 buf[5];
    int n = 0;
    buf[n++] = static_cast<u8>(v & 0x7F);
    while (v >>= 7) buf[n++] = static_cast<u8>((v & 0x7F) | 0x80);
    while (n) out.push_back(buf[--n]);
}

// One EVNT chunk to a format-0 SMF.
Bytes convertEvents(ByteSpan d) {
    std::vector<Event> events;
    u32 time = 0;
    std::size_t p = 0;
    int seq = 0;
    while (p < d.size()) {
        u8 b = d[p];
        if (b < 0x80) {  // interval: delay bytes add up
            time += b;
            ++p;
            continue;
        }
        ++p;
        const u8 type = b & 0xF0;
        if (b == 0xFF) {  // meta
            if (p + 1 > d.size()) break;
            u8 meta = d[p++];
            u32 len = readVlq(d, p);
            if (p + len > d.size()) break;
            if (meta == 0x2F) break;   // end of track
            if (meta != 0x51) {        // tempo is fixed (120 Hz clock)
                Event e{time, 1 + seq++, {0xFF, meta}};
                writeVlq(e.bytes, len);
                e.bytes.insert(e.bytes.end(), d.begin() + static_cast<std::ptrdiff_t>(p), d.begin() + static_cast<std::ptrdiff_t>(p + len));
                events.push_back(std::move(e));
            }
            p += len;
        } else if (b == 0xF0 || b == 0xF7) {  // sysex
            u32 len = readVlq(d, p);
            if (p + len > d.size()) break;
            Event e{time, 1 + seq++, {b}};
            writeVlq(e.bytes, len);
            e.bytes.insert(e.bytes.end(), d.begin() + static_cast<std::ptrdiff_t>(p), d.begin() + static_cast<std::ptrdiff_t>(p + len));
            events.push_back(std::move(e));
            p += len;
        } else if (type == 0x90) {  // note on with its duration
            if (p + 2 > d.size()) break;
            u8 note = d[p], vel = d[p + 1];
            p += 2;
            u32 dur = readVlq(d, p);
            events.push_back({time, 1 + seq++, {b, note, vel}});
            events.push_back({time + dur, 0, {static_cast<u8>(0x80 | (b & 0x0F)), note, 0}});
        } else if (type == 0xC0 || type == 0xD0) {
            if (p + 1 > d.size()) break;
            events.push_back({time, 1 + seq++, {b, d[p]}});
            p += 1;
        } else {  // 0x80, 0xA0, 0xB0, 0xE0: two data bytes
            if (p + 2 > d.size()) break;
            u8 a = d[p], c = d[p + 1];
            p += 2;
            // XMIDI's own controllers (loops, branches, banks: 0x6E..0x78) are dropped.
            if (type == 0xB0 && a >= 0x6E && a <= 0x78) continue;
            events.push_back({time, 1 + seq++, {b, a, c}});
        }
    }
    std::stable_sort(events.begin(), events.end(), [](const Event& x, const Event& y) {
        return x.time != y.time ? x.time < y.time : x.order < y.order;
    });
    Bytes track;
    // Tempo: 500000 us per quarter, 60 ticks per quarter -> 120 ticks per second.
    track.insert(track.end(), {0x00, 0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20});
    u32 last = 0;
    for (const Event& e : events) {
        writeVlq(track, e.time - last);
        last = e.time;
        track.insert(track.end(), e.bytes.begin(), e.bytes.end());
    }
    track.insert(track.end(), {0x00, 0xFF, 0x2F, 0x00});
    Bytes smf = {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 60, 'M', 'T', 'r', 'k'};
    u32 n = static_cast<u32>(track.size());
    smf.insert(smf.end(), {static_cast<u8>(n >> 24), static_cast<u8>(n >> 16), static_cast<u8>(n >> 8), static_cast<u8>(n)});
    smf.insert(smf.end(), track.begin(), track.end());
    return smf;
}

// Walks IFF chunks in [begin, end), collecting EVNT chunks in order.
void walk(ByteSpan d, std::size_t begin, std::size_t end, std::vector<Bytes>& out) {
    std::size_t p = begin;
    while (p + 8 <= end) {
        u32 len = be32(d, p + 4);
        std::size_t body = p + 8;
        if (body + len > end) break;
        if (tagAt(d, p, "FORM") || tagAt(d, p, "CAT ")) {
            walk(d, body + 4, body + len, out);  // skip the form type
        } else if (tagAt(d, p, "EVNT")) {
            out.push_back(convertEvents(d.subspan(body, len)));
        }
        p = body + len + (len & 1);
    }
}

}  // namespace

std::vector<Bytes> xmidiToSmf(ByteSpan data) {
    std::vector<Bytes> out;
    if (!tagAt(data, 0, "FORM")) throw std::runtime_error("not an XMIDI file");
    walk(data, 0, data.size(), out);
    return out;
}

}  // namespace s2
