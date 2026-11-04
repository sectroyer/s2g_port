// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <initializer_list>

namespace s2test {

// Little helper to assemble binary test inputs.
struct Buf {
    s2::Bytes b;
    Buf& u8(int v) {
        b.push_back(static_cast<s2::u8>(v));
        return *this;
    }
    Buf& u16(int v) { return u8(v & 0xFF).u8((v >> 8) & 0xFF); }
    Buf& u32(s2::u32 v) { return u16(static_cast<int>(v & 0xFFFF)).u16(static_cast<int>(v >> 16)); }
    Buf& u16be(int v) { return u8((v >> 8) & 0xFF).u8(v & 0xFF); }
    Buf& u32be(s2::u32 v) { return u16be(static_cast<int>(v >> 16)).u16be(static_cast<int>(v & 0xFFFF)); }
    Buf& bytes(std::initializer_list<int> l) {
        for (int v : l) u8(v);
        return *this;
    }
    Buf& str(const char* s) {
        while (*s) u8(*s++);
        return *this;
    }
    Buf& append(const s2::Bytes& o) {
        b.insert(b.end(), o.begin(), o.end());
        return *this;
    }
    Buf& zeros(std::size_t n) {
        b.insert(b.end(), n, 0);
        return *this;
    }
};

// Encodes a bitmap payload with the shared (types 2/4/7) header around row data.
inline s2::Bytes bitmapPayload(int nx, int ny, int w, int h, const std::vector<s2::Bytes>& rows) {
    Buf data;
    std::size_t off = static_cast<std::size_t>(h) * 2;
    for (const auto& r : rows) {
        data.u16(static_cast<int>(off));
        off += r.size();
    }
    for (const auto& r : rows) data.append(r);
    Buf out;
    out.u16(nx).u16(ny).u32(0).u16(w).u16(h).u16(1).u32(static_cast<s2::u32>(data.b.size())).append(data.b);
    return out.b;
}

}  // namespace s2test
