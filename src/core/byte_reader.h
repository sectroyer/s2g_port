// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <string>

namespace s2 {

// Bounds-checked little-endian reader over a byte span.
class ByteReader {
public:
    explicit ByteReader(ByteSpan data, std::size_t pos = 0) : data_(data), pos_(pos) {}

    std::size_t pos() const { return pos_; }
    std::size_t size() const { return data_.size(); }
    std::size_t remaining() const { return pos_ <= data_.size() ? data_.size() - pos_ : 0; }
    bool eof() const { return pos_ >= data_.size(); }
    ByteSpan data() const { return data_; }

    void seek(std::size_t pos) {
        if (pos > data_.size()) fail("seek past end");
        pos_ = pos;
    }
    void skip(std::size_t n) {
        need(n);
        pos_ += n;
    }

    u8 u8_() {
        need(1);
        return data_[pos_++];
    }
    u16 u16le() {
        need(2);
        u16 v = static_cast<u16>(data_[pos_] | (data_[pos_ + 1] << 8));
        pos_ += 2;
        return v;
    }
    s16 s16le() { return static_cast<s16>(u16le()); }
    u32 u32le() {
        need(4);
        u32 v = static_cast<u32>(data_[pos_]) | (static_cast<u32>(data_[pos_ + 1]) << 8) |
                (static_cast<u32>(data_[pos_ + 2]) << 16) | (static_cast<u32>(data_[pos_ + 3]) << 24);
        pos_ += 4;
        return v;
    }
    u16 u16be() {
        need(2);
        u16 v = static_cast<u16>((data_[pos_] << 8) | data_[pos_ + 1]);
        pos_ += 2;
        return v;
    }
    u32 u32be() {
        need(4);
        u32 v = (static_cast<u32>(data_[pos_]) << 24) | (static_cast<u32>(data_[pos_ + 1]) << 16) |
                (static_cast<u32>(data_[pos_ + 2]) << 8) | static_cast<u32>(data_[pos_ + 3]);
        pos_ += 4;
        return v;
    }

    ByteSpan bytes(std::size_t n) {
        need(n);
        ByteSpan s = data_.subspan(pos_, n);
        pos_ += n;
        return s;
    }

    // Fixed-size NUL-padded string field.
    std::string fixedString(std::size_t n) {
        ByteSpan s = bytes(n);
        std::size_t len = 0;
        while (len < n && s[len] != 0) ++len;
        return std::string(reinterpret_cast<const char*>(s.data()), len);
    }

    [[noreturn]] void fail(const std::string& what) const {
        throw FormatError(what + " (at offset " + std::to_string(pos_) + ")");
    }

private:
    void need(std::size_t n) const {
        if (n > remaining()) fail("unexpected end of data: need " + std::to_string(n) + " bytes");
    }

    ByteSpan data_;
    std::size_t pos_;
};

}  // namespace s2
