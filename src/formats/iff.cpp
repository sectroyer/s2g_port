// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/iff.h"

#include <cstring>
#include <string>

namespace s2 {

namespace {

bool tagIs(ByteSpan tag, const char* s) { return std::memcmp(tag.data(), s, 4) == 0; }

Bytes unpackByteRun1(ByteSpan src, std::size_t expected) {
    Bytes out;
    out.reserve(expected);
    std::size_t i = 0;
    while (out.size() < expected && i < src.size()) {
        auto c = static_cast<signed char>(src[i++]);
        if (c >= 0) {
            std::size_t n = static_cast<std::size_t>(c) + 1;
            if (i + n > src.size()) throw FormatError("IFF: ByteRun1 literal overruns BODY");
            out.insert(out.end(), src.begin() + static_cast<std::ptrdiff_t>(i),
                       src.begin() + static_cast<std::ptrdiff_t>(i + n));
            i += n;
        } else if (c != -128) {
            if (i >= src.size()) throw FormatError("IFF: ByteRun1 run overruns BODY");
            out.insert(out.end(), static_cast<std::size_t>(1 - c), src[i++]);
        }
    }
    if (out.size() < expected) throw FormatError("IFF: BODY too short");
    out.resize(expected);
    return out;
}

}  // namespace

IffImage parseIff(ByteSpan data) {
    ByteReader r(data);
    if (!tagIs(r.bytes(4), "FORM")) r.fail("IFF: missing FORM");
    u32 formSize = r.u32be();
    std::size_t end = std::min<std::size_t>(data.size(), 8 + static_cast<std::size_t>(formSize));
    ByteSpan formType = r.bytes(4);
    bool planar = tagIs(formType, "ILBM");
    if (!planar && !tagIs(formType, "PBM ")) r.fail("IFF: unsupported FORM type");

    IffImage img;
    int planes = 8, compression = 0;
    bool haveHeader = false, haveBody = false;
    while (r.pos() + 8 <= end) {
        ByteSpan tag = r.bytes(4);
        u32 size = r.u32be();
        ByteSpan chunk = r.bytes(size);
        if (size & 1) r.skip(std::min<std::size_t>(1, r.remaining()));
        if (tagIs(tag, "BMHD")) {
            ByteReader h(chunk);
            img.width = h.u16be();
            img.height = h.u16be();
            h.skip(4);
            planes = h.u8_();
            h.u8_();  // masking
            compression = h.u8_();
            haveHeader = true;
        } else if (tagIs(tag, "CMAP")) {
            Palette p;
            for (std::size_t i = 0; i < 256 && i * 3 + 2 < chunk.size(); ++i)
                p.colors[i] = {chunk[i * 3], chunk[i * 3 + 1], chunk[i * 3 + 2]};
            img.palette = p;
        } else if (tagIs(tag, "CRNG")) {
            ByteReader c(chunk);
            c.skip(2);
            ColorRange cr;
            cr.rate = c.u16be();
            cr.flags = c.u16be();
            cr.low = c.u8_();
            cr.high = c.u8_();
            img.colorRanges.push_back(cr);
        } else if (tagIs(tag, "BODY")) {
            if (!haveHeader) r.fail("IFF: BODY before BMHD");
            auto w = static_cast<std::size_t>(img.width), h = static_cast<std::size_t>(img.height);
            std::size_t rowBytes = planar ? ((w + 15) / 16) * 2 * static_cast<std::size_t>(planes) : (w + 1) & ~std::size_t(1);
            Bytes raw = compression == 1 ? unpackByteRun1(chunk, rowBytes * h) : Bytes(chunk.begin(), chunk.end());
            if (raw.size() < rowBytes * h) r.fail("IFF: BODY too short");
            img.pixels.assign(w * h, 0);
            for (std::size_t y = 0; y < h; ++y) {
                const u8* row = raw.data() + y * rowBytes;
                if (!planar) {
                    std::memcpy(img.pixels.data() + y * w, row, w);
                    continue;
                }
                std::size_t planeBytes = ((w + 15) / 16) * 2;
                for (std::size_t x = 0; x < w; ++x) {
                    u8 v = 0;
                    for (int p = 0; p < planes; ++p)
                        if (row[static_cast<std::size_t>(p) * planeBytes + x / 8] & (0x80 >> (x % 8))) v |= static_cast<u8>(1 << p);
                    img.pixels[y * w + x] = v;
                }
            }
            haveBody = true;
        }
    }
    if (!haveBody) r.fail("IFF: no BODY chunk");
    return img;
}

Palette cyclePalette(const Palette& base, const std::vector<ColorRange>& ranges, std::uint64_t ms) {
    Palette p = base;
    for (const ColorRange& r : ranges) {
        if (r.rate <= 0 || r.high <= r.low) continue;
        auto n = static_cast<std::uint64_t>(r.high - r.low + 1);
        // steps = ms * rate * 60 / (16384 * 1000)
        std::uint64_t steps = ms * static_cast<std::uint64_t>(r.rate) * 60 / 16384000;
        auto shift = static_cast<int>(steps % n);
        for (int i = r.low; i <= r.high; ++i) {
            int src = r.low + ((i - r.low - shift) % static_cast<int>(n) + static_cast<int>(n)) % static_cast<int>(n);
            p.colors[static_cast<std::size_t>(i)] = base.colors[static_cast<std::size_t>(src)];
        }
    }
    return p;
}

}  // namespace s2
