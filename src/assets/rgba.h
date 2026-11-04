// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/bitmap.h"

namespace s2 {

// Start of the 4-shade player color ramp in the game palettes (first player = blue).
constexpr int kPlayerColorBase = 128;

// RGBA8888 (byte order R,G,B,A) conversion of decoded images.
Bytes bitmapToRgba(const Bitmap& b, const Palette& pal, int playerColorBase = kPlayerColorBase);
Bytes indexedToRgba(const Bytes& px, const Palette& pal);

}  // namespace s2
