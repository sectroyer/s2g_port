// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/bitmap.h"

#include <optional>

namespace s2 {

// CRNG color-cycling range. rate: 16384 = 60 steps per second; 0 = static.
struct ColorRange {
    int low = 0, high = 0;
    int rate = 0;
    int flags = 0;
};

// IFF FORM PBM (chunky) or ILBM (planar) image. See docs/formats/iff.md.
struct IffImage {
    int width = 0;
    int height = 0;
    Bytes pixels;  // width * height palette indices
    std::optional<Palette> palette;
    std::vector<ColorRange> colorRanges;
};

// Palette with every cycling range (rate > 0) advanced to time `ms`.
Palette cyclePalette(const Palette& base, const std::vector<ColorRange>& ranges, std::uint64_t ms);

IffImage parseIff(ByteSpan data);

}  // namespace s2
