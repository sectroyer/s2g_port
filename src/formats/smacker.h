// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/bitmap.h"

#include <array>
#include <vector>

namespace s2 {

// Smacker video (SMK2), as used for the game's introduction. See
// docs/formats/smacker.md. Frames are decoded one after another.
class SmackerVideo {
public:
    explicit SmackerVideo(Bytes data);  // throws FormatError

    int width() const { return width_; }
    int height() const { return height_; }
    int frames() const { return frames_; }
    double frameMs() const { return frameMs_; }
    // The first audio track: rate in Hz, channels, bits per sample (0 when none).
    int audioRate() const { return audioRate_; }
    int audioChannels() const { return audioChannels_; }
    int audioBits() const { return audioBits_; }

    // Decodes the next frame; false after the last one.
    bool next();
    int current() const { return frame_ - 1; }
    const Bytes& pixels() const { return pixels_; }     // width * height palette indices
    const Palette& palette() const { return palette_; }
    const Bytes& audio() const { return audio_; }       // this frame's samples (interleaved)

    // A Huffman tree: nodes with two children or a leaf value.
    struct Tree {
        struct Node {
            int child[2] = {-1, -1};
            int value = 0;
        };
        std::vector<Node> nodes;  // empty: always 0, reads nothing
    };

private:
    struct BigTree {
        Tree tree;
        std::array<int, 3> escapeLeaf{-1, -1, -1};
        std::array<int, 3> last{};
    };
    Bytes data_;
    int width_ = 0, height_ = 0, frames_ = 0;
    double frameMs_ = 100;
    bool smk4_ = false;
    int audioRate_ = 0, audioChannels_ = 0, audioBits_ = 0;
    bool audioCompressed_ = false;
    std::vector<std::size_t> offsets_, sizes_;
    std::vector<u8> types_;
    BigTree mmap_, mclr_, full_, type_;
    int frame_ = 0;
    Bytes pixels_, audio_;
    Palette palette_;

    void decodePalette(const u8* p, std::size_t size);
    void decodeAudio(const u8* p, std::size_t size);
    void decodeVideo(const u8* p, std::size_t size);
};

}  // namespace s2
