// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <array>
#include <cstring>
#include <deque>
#include <optional>
#include <string>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace s2 {

// Symmetric binary (de)serialization: the same `serialize(archive)` code
// writes with a Writer and reads with a Reader. Little-endian, no padding.
// `version`: the saved game's format; fields added in a later version are
// only read from saves that have them (see docs/formats/savegame.md).
struct Writer {
    static constexpr bool kReading = false;
    u32 version = 0xFFFFFFFFu;  // writes everything
    Bytes out;
    template <typename T>
    void raw(const T& v) {
        static_assert(std::is_trivially_copyable_v<T>);
        u8 buf[sizeof(T)];
        std::memcpy(buf, &v, sizeof(T));
        out.insert(out.end(), buf, buf + sizeof(T));
    }
};

struct Reader {
    static constexpr bool kReading = true;
    ByteSpan in;
    std::size_t pos = 0;
    u32 version = 0xFFFFFFFFu;
    template <typename T>
    void raw(T& v) {
        static_assert(std::is_trivially_copyable_v<T>);
        if (pos + sizeof(T) > in.size()) throw std::runtime_error("save game: unexpected end");
        std::memcpy(&v, in.data() + pos, sizeof(T));
        pos += sizeof(T);
    }
};

template <typename A, typename T>
std::enable_if_t<std::is_arithmetic_v<T> || std::is_enum_v<T>> io(A& a, T& v) {
    a.raw(v);
}

template <typename A, typename T, std::size_t N>
void io(A& a, std::array<T, N>& v) {
    for (auto& x : v) io(a, x);
}

template <typename A, typename T, std::size_t N>
void io(A& a, T (&v)[N]) {
    for (auto& x : v) io(a, x);
}

template <typename A>
u32 ioSize(A& a, std::size_t n) {
    u32 size = static_cast<u32>(n);
    a.raw(size);
    if (size > 100000000u) throw std::runtime_error("save game: bad size");
    return size;
}

template <typename A, typename T>
void io(A& a, std::vector<T>& v) {
    u32 n = ioSize(a, v.size());
    if constexpr (A::kReading) v.clear(), v.resize(n);  // fresh elements: fields a save lacks keep their defaults
    for (auto& x : v) io(a, x);
}

template <typename A>
void io(A& a, std::string& v) {
    u32 n = ioSize(a, v.size());
    if constexpr (A::kReading) v.assign(n, '\0');
    for (char& c : v) a.raw(c);
}

template <typename A, typename T>
void io(A& a, std::deque<T>& v) {
    u32 n = ioSize(a, v.size());
    if constexpr (A::kReading) v.clear(), v.resize(n);  // fresh elements: fields a save lacks keep their defaults
    for (auto& x : v) io(a, x);
}

template <typename A, typename T>
void io(A& a, std::optional<T>& v) {
    bool has = v.has_value();
    io(a, has);
    if constexpr (A::kReading) {
        if (has) v.emplace();
        else v.reset();
    }
    if (has) io(a, *v);
}

// Structs with a `serialize(A&)` member.
template <typename A, typename T>
auto io(A& a, T& v) -> decltype(v.serialize(a), void()) {
    v.serialize(a);
}

}  // namespace s2
