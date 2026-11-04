// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/smacker.h"

#include <algorithm>
#include <cstring>

namespace s2 {

namespace {

// Bits are read from the lowest bit of each byte first.
class BitReader {
public:
    BitReader(const u8* p, std::size_t size) : p_(p), size_(size) {}
    int bit() {
        if (pos_ >= size_ * 8) return 0;
        const int b = (p_[pos_ >> 3] >> (pos_ & 7)) & 1;
        ++pos_;
        return b;
    }
    int bits(int n) {
        int v = 0;
        for (int i = 0; i < n; ++i) v |= bit() << i;
        return v;
    }
    std::size_t position() const { return pos_; }

private:
    const u8* p_;
    std::size_t size_;
    std::size_t pos_ = 0;
};

using Tree = SmackerVideo::Tree;

// A small tree of 8-bit values: 1 = branch (0 child, then 1 child), 0 = leaf + 8 bits.
int readSmallNode(BitReader& r, Tree& t, int depth) {
    if (depth > 32) throw FormatError("smacker: tree too deep");
    const int index = static_cast<int>(t.nodes.size());
    t.nodes.emplace_back();
    if (!r.bit()) {
        t.nodes[static_cast<std::size_t>(index)].value = r.bits(8);
    } else {
        const int a = readSmallNode(r, t, depth + 1);
        t.nodes[static_cast<std::size_t>(index)].child[0] = a;
        const int b = readSmallNode(r, t, depth + 1);
        t.nodes[static_cast<std::size_t>(index)].child[1] = b;
    }
    return index;
}

Tree readSmallTree(BitReader& r) {
    Tree t;
    if (r.bit()) {
        readSmallNode(r, t, 0);
        r.bit();  // end of the tree
    }
    return t;
}

int decode(BitReader& r, const Tree& t) {
    if (t.nodes.empty()) return 0;
    int i = 0;
    for (int guard = 0; t.nodes[static_cast<std::size_t>(i)].child[0] >= 0 && guard < 64; ++guard)
        i = t.nodes[static_cast<std::size_t>(i)].child[r.bit()];
    return t.nodes[static_cast<std::size_t>(i)].value;
}

constexpr std::array<int, 64> kBlockRuns = [] {
    std::array<int, 64> a{};
    for (int i = 0; i < 59; ++i) a[static_cast<std::size_t>(i)] = i + 1;
    a[59] = 128, a[60] = 256, a[61] = 512, a[62] = 1024, a[63] = 2048;
    return a;
}();

u32 le32(const u8* p) { return static_cast<u32>(p[0] | p[1] << 8 | p[2] << 16) | static_cast<u32>(p[3]) << 24; }

}  // namespace

SmackerVideo::SmackerVideo(Bytes data) : data_(std::move(data)) {
    const u8* d = data_.data();
    if (data_.size() < 104 || (std::memcmp(d, "SMK2", 4) != 0 && std::memcmp(d, "SMK4", 4) != 0)) throw FormatError("not a Smacker video");
    smk4_ = d[3] == '4';
    width_ = static_cast<int>(le32(d + 4));
    height_ = static_cast<int>(le32(d + 8));
    frames_ = static_cast<int>(le32(d + 12));
    const auto rate = static_cast<s32>(le32(d + 16));
    frameMs_ = rate > 0 ? rate : rate < 0 ? -rate / 100.0 : 100.0;
    if (width_ <= 0 || height_ <= 0 || width_ > 2048 || height_ > 2048 || frames_ <= 0 || frames_ > 100000) throw FormatError("smacker: bad header");
    const u32 treesSize = le32(d + 52);
    const u32 audioFlags = le32(d + 72);
    if (audioFlags & 0x40000000u) {
        audioCompressed_ = (audioFlags & 0x80000000u) != 0;
        audioBits_ = (audioFlags & 0x20000000u) ? 16 : 8;
        audioChannels_ = (audioFlags & 0x10000000u) ? 2 : 1;
        audioRate_ = static_cast<int>(audioFlags & 0xFFFFFF);
    }
    std::size_t pos = 104;
    const auto n = static_cast<std::size_t>(frames_);
    if (data_.size() < pos + 5 * n + treesSize) throw FormatError("smacker: truncated");
    sizes_.resize(n);
    for (std::size_t i = 0; i < n; ++i) sizes_[i] = le32(d + pos + 4 * i) & ~3u;
    pos += 4 * n;
    types_.assign(d + pos, d + pos + n);
    pos += n;
    // The four big trees: present bit, low and high byte trees, three escapes, the tree.
    BitReader r(d + pos, treesSize);
    for (BigTree* bt : {&mmap_, &mclr_, &full_, &type_}) {
        if (!r.bit()) continue;
        Tree lo = readSmallTree(r), hi = readSmallTree(r);
        std::array<int, 3> esc{};
        for (int& e : esc) e = r.bits(16);
        // Leaves: a low and a high byte; an escape value marks a "last value" leaf.
        auto readBig = [&](auto&& self, int depth) -> int {
            if (depth > 40) throw FormatError("smacker: tree too deep");
            const int index = static_cast<int>(bt->tree.nodes.size());
            bt->tree.nodes.emplace_back();
            if (!r.bit()) {
                int v = decode(r, lo) | decode(r, hi) << 8;
                for (int k = 0; k < 3; ++k)
                    if (v == esc[static_cast<std::size_t>(k)] && bt->escapeLeaf[static_cast<std::size_t>(k)] < 0) {
                        bt->escapeLeaf[static_cast<std::size_t>(k)] = index;
                        v = 0;
                        break;
                    }
                bt->tree.nodes[static_cast<std::size_t>(index)].value = v;
            } else {
                const int a = self(self, depth + 1);
                bt->tree.nodes[static_cast<std::size_t>(index)].child[0] = a;
                const int b = self(self, depth + 1);
                bt->tree.nodes[static_cast<std::size_t>(index)].child[1] = b;
            }
            return index;
        };
        readBig(readBig, 0);
        r.bit();  // end of the tree
    }
    pos += treesSize;
    offsets_.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        offsets_[i] = pos;
        pos += sizes_[i];
    }
    if (pos > data_.size()) throw FormatError("smacker: truncated frames");
    pixels_.assign(static_cast<std::size_t>(width_ * height_), 0);
}

bool SmackerVideo::next() {
    if (frame_ >= frames_) return false;
    const auto f = static_cast<std::size_t>(frame_++);
    const u8* p = data_.data() + offsets_[f];
    std::size_t left = sizes_[f];
    audio_.clear();
    if (types_[f] & 1) {
        const std::size_t size = left ? static_cast<std::size_t>(p[0]) * 4 : 0;
        if (size == 0 || size > left) throw FormatError("smacker: bad palette chunk");
        decodePalette(p + 1, size - 1);
        p += size, left -= size;
    }
    for (int t = 0; t < 7; ++t) {
        if (!(types_[f] & (2 << t))) continue;
        if (left < 4) throw FormatError("smacker: bad audio chunk");
        const std::size_t size = le32(p);
        if (size < 4 || size > left) throw FormatError("smacker: bad audio chunk");
        if (t == 0) decodeAudio(p + 4, size - 4);
        p += size, left -= size;
    }
    decodeVideo(p, left);
    return true;
}

// Palette changes against the last palette: skip n, copy n from an index of
// the last, or a new 6-bit colour.
void SmackerVideo::decodePalette(const u8* p, std::size_t size) {
    const Palette old = palette_;
    auto scale = [](int v) { return static_cast<u8>((v & 63) << 2 | (v & 63) >> 4); };
    std::size_t i = 0;
    int j = 0;
    while (j < 256 && i < size) {
        const u8 t = p[i++];
        if (t & 0x80) {
            j += (t & 0x7F) + 1;
        } else if (t & 0x40) {
            if (i >= size) break;
            int src = p[i++];
            for (int k = 0; k < (t & 0x3F) + 1 && j < 256 && src < 256; ++k) palette_.colors[static_cast<std::size_t>(j++)] = old.colors[static_cast<std::size_t>(src++)];
        } else {
            if (i + 2 > size) break;
            Rgb& c = palette_.colors[static_cast<std::size_t>(j++)];
            c.r = scale(t), c.g = scale(p[i]), c.b = scale(p[i + 1]);
            i += 2;
        }
    }
}

// The audio: deltas through one Huffman tree per channel (8-bit samples).
void SmackerVideo::decodeAudio(const u8* p, std::size_t size) {
    if (size < 4 || audioBits_ == 0) return;
    if (!audioCompressed_) {
        audio_.assign(p, p + size);
        return;
    }
    const u32 unpacked = le32(p);
    BitReader r(p + 4, size - 4);
    if (!r.bit()) return;
    const bool stereo = r.bit() != 0;
    const bool wide = r.bit() != 0;
    std::vector<Tree> trees;
    for (int i = 0; i < (1 << ((wide ? 1 : 0) + (stereo ? 1 : 0))); ++i) trees.push_back(readSmallTree(r));
    if (wide) {
        // 16-bit samples: low and high byte trees per channel.
        std::array<int, 2> pred{};
        for (int c = stereo ? 1 : 0; c >= 0; --c) {
            int v = r.bits(16);
            v = static_cast<s16>(static_cast<u16>((v & 0xFF) << 8 | (v >> 8)));
            pred[static_cast<std::size_t>(c)] = v;
        }
        auto put = [&](int v) {
            audio_.push_back(static_cast<u8>(v & 0xFF));
            audio_.push_back(static_cast<u8>((v >> 8) & 0xFF));
        };
        const int ch = stereo ? 2 : 1;
        for (int c = 0; c < ch; ++c) put(pred[static_cast<std::size_t>(c)]);
        for (u32 i = static_cast<u32>(ch) * 2; i < unpacked; i += 2) {
            const int c = stereo ? static_cast<int>((i / 2) & 1) : 0;
            const int lo = decode(r, trees[static_cast<std::size_t>(2 * c)]), hi = decode(r, trees[static_cast<std::size_t>(2 * c + 1)]);
            pred[static_cast<std::size_t>(c)] = static_cast<s16>(pred[static_cast<std::size_t>(c)] + static_cast<s16>(lo | hi << 8));
            put(pred[static_cast<std::size_t>(c)]);
        }
        return;
    }
    std::array<int, 2> pred{};
    for (int c = stereo ? 1 : 0; c >= 0; --c) pred[static_cast<std::size_t>(c)] = r.bits(8);
    const int ch = stereo ? 2 : 1;
    for (int c = 0; c < ch; ++c) audio_.push_back(static_cast<u8>(pred[static_cast<std::size_t>(c)]));
    for (u32 i = static_cast<u32>(ch); i < unpacked; ++i) {
        const int c = stereo ? static_cast<int>(i & 1) : 0;
        pred[static_cast<std::size_t>(c)] = (pred[static_cast<std::size_t>(c)] + static_cast<s8>(decode(r, trees[static_cast<std::size_t>(c)]))) & 0xFF;
        audio_.push_back(static_cast<u8>(pred[static_cast<std::size_t>(c)]));
    }
}

// 4x4 blocks in rows: a type code gives the kind and how many blocks it covers.
void SmackerVideo::decodeVideo(const u8* p, std::size_t size) {
    BitReader r(p, size);
    for (BigTree* bt : {&mmap_, &mclr_, &full_, &type_}) bt->last = {0, 0, 0};
    auto get = [&](BigTree& bt) {
        if (bt.tree.nodes.empty()) return 0;
        int i = 0;
        for (int guard = 0; bt.tree.nodes[static_cast<std::size_t>(i)].child[0] >= 0 && guard < 64; ++guard)
            i = bt.tree.nodes[static_cast<std::size_t>(i)].child[r.bit()];
        int v = bt.tree.nodes[static_cast<std::size_t>(i)].value;
        for (int k = 0; k < 3; ++k)
            if (i == bt.escapeLeaf[static_cast<std::size_t>(k)]) v = bt.last[static_cast<std::size_t>(k)];
        if (v != bt.last[0]) bt.last[2] = bt.last[1], bt.last[1] = bt.last[0], bt.last[0] = v;
        return v;
    };
    const int bw = width_ / 4, bh = height_ / 4, blocks = bw * bh;
    int blk = 0;
    auto at = [&](int b, int row) { return pixels_.data() + static_cast<std::size_t>(((b / bw) * 4 + row) * width_ + (b % bw) * 4); };
    while (blk < blocks) {
        const int t = get(type_);
        int run = kBlockRuns[static_cast<std::size_t>((t >> 2) & 0x3F)];
        switch (t & 3) {
            case 0:  // two colours, a bit per pixel
                for (; run > 0 && blk < blocks; --run, ++blk) {
                    const int clr = get(mclr_);
                    int map = get(mmap_);
                    const u8 hi = static_cast<u8>(clr >> 8), lo = static_cast<u8>(clr & 0xFF);
                    for (int y = 0; y < 4; ++y) {
                        u8* o = at(blk, y);
                        for (int x = 0; x < 4; ++x, map >>= 1) o[x] = (map & 1) ? hi : lo;
                    }
                }
                break;
            case 1: {  // every pixel
                int mode = 0;
                if (smk4_) {
                    if (r.bit()) mode = 1;
                    else if (r.bit()) mode = 2;
                }
                for (; run > 0 && blk < blocks; --run, ++blk) {
                    if (mode == 0) {
                        for (int y = 0; y < 4; ++y) {
                            u8* o = at(blk, y);
                            int v = get(full_);
                            o[2] = static_cast<u8>(v & 0xFF), o[3] = static_cast<u8>(v >> 8);
                            v = get(full_);
                            o[0] = static_cast<u8>(v & 0xFF), o[1] = static_cast<u8>(v >> 8);
                        }
                    } else if (mode == 1) {
                        for (int y = 0; y < 4; y += 2) {
                            int v = get(full_);
                            for (int k = 0; k < 2; ++k) {
                                u8* o = at(blk, y + k);
                                o[0] = o[1] = static_cast<u8>(v & 0xFF), o[2] = o[3] = static_cast<u8>(v >> 8);
                            }
                        }
                    } else {
                        for (int y = 0; y < 4; y += 2) {
                            const int a = get(full_), b = get(full_);
                            for (int k = 0; k < 2; ++k) {
                                u8* o = at(blk, y + k);
                                o[0] = static_cast<u8>(a & 0xFF), o[1] = static_cast<u8>(a >> 8), o[2] = static_cast<u8>(b & 0xFF), o[3] = static_cast<u8>(b >> 8);
                            }
                        }
                    }
                }
                break;
            }
            case 2:  // unchanged
                blk += run;
                break;
            default: {  // one colour
                const u8 c = static_cast<u8>(t >> 8);
                for (; run > 0 && blk < blocks; --run, ++blk)
                    for (int y = 0; y < 4; ++y) std::memset(at(blk, y), c, 4);
                break;
            }
        }
    }
}

}  // namespace s2
