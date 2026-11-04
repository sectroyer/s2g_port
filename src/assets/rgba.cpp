// SPDX-License-Identifier: GPL-3.0-or-later
#include "assets/rgba.h"

namespace s2 {

constexpr u8 kShadowAlpha = 0x80;

Bytes bitmapToRgba(const Bitmap& b, const Palette& pal, int playerColorBase) {
    Bytes out(b.index.size() * 4, 0);
    for (std::size_t i = 0; i < b.index.size(); ++i) {
        u8* o = &out[i * 4];
        switch (b.kind[i]) {
            case PixelKind::Transparent: break;
            case PixelKind::Opaque:
            case PixelKind::Player: {
                int idx = b.kind[i] == PixelKind::Player ? playerColorBase + b.index[i] : b.index[i];
                const Rgb& c = pal.colors[static_cast<std::size_t>(idx & 0xFF)];
                o[0] = c.r, o[1] = c.g, o[2] = c.b, o[3] = 255;
                break;
            }
            case PixelKind::Shadow: o[3] = kShadowAlpha; break;
        }
    }
    return out;
}

Bytes indexedToRgba(const Bytes& px, const Palette& pal) {
    Bytes out(px.size() * 4);
    for (std::size_t i = 0; i < px.size(); ++i) {
        const Rgb& c = pal.colors[px[i]];
        out[i * 4] = c.r, out[i * 4 + 1] = c.g, out[i * 4 + 2] = c.b, out[i * 4 + 3] = 255;
    }
    return out;
}

}  // namespace s2
