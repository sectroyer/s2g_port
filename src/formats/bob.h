// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/bitmap.h"

namespace s2 {

// Figure animation set (CARRIER.BOB, CARRIER2.BOB, JOBS.BOB). See docs/formats/bob.md.
struct BobSet {
    static constexpr int kWidth = 32;
    static constexpr int kHotspotX = 16;
    static constexpr int kDirections = 6;
    static constexpr int kBodies = 96;

    struct Link {
        u16 overlay = 0;
        u16 flag = 0;
    };

    std::vector<Bitmap> bodies;    // 96
    std::vector<Bitmap> overlays;  // decoded with the blob of the first link using them
    std::vector<bool> overlayUsed;
    std::vector<Link> links;
};

BobSet parseBob(ByteSpan data);

}  // namespace s2
