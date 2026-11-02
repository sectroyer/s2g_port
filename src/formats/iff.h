#pragma once

#include "formats/bitmap.h"

#include <optional>

namespace s2 {

// IFF FORM PBM (chunky) or ILBM (planar) image. See docs/formats/iff.md.
struct IffImage {
    int width = 0;
    int height = 0;
    Bytes pixels;  // width * height palette indices
    std::optional<Palette> palette;
};

IffImage parseIff(ByteSpan data);

}  // namespace s2
