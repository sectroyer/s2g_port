#include "png.h"

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#endif
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace s2dump {

using namespace s2;

std::vector<u8> bitmapToRgba(const Bitmap& b, const Palette& pal) {
    std::vector<u8> out(static_cast<std::size_t>(b.width * b.height) * 4, 0);
    for (std::size_t i = 0; i < b.index.size(); ++i) {
        u8* o = &out[i * 4];
        switch (b.kind[i]) {
            case PixelKind::Transparent: break;
            case PixelKind::Opaque:
            case PixelKind::Player: {
                int idx = b.kind[i] == PixelKind::Player ? kPreviewPlayerColor + b.index[i] : b.index[i];
                const Rgb& c = pal.colors[static_cast<std::size_t>(idx & 0xFF)];
                o[0] = c.r, o[1] = c.g, o[2] = c.b, o[3] = 255;
                break;
            }
            case PixelKind::Shadow: o[3] = 0x80; break;
        }
    }
    return out;
}

std::vector<u8> indexedToRgba(const Bytes& px, const Palette& pal) {
    std::vector<u8> out(px.size() * 4);
    for (std::size_t i = 0; i < px.size(); ++i) {
        const Rgb& c = pal.colors[px[i]];
        out[i * 4] = c.r, out[i * 4 + 1] = c.g, out[i * 4 + 2] = c.b, out[i * 4 + 3] = 255;
    }
    return out;
}

bool writePng(const std::filesystem::path& path, int w, int h, const std::vector<u8>& rgba) {
    if (w <= 0 || h <= 0) return false;
    return stbi_write_png(path.string().c_str(), w, h, 4, rgba.data(), w * 4) != 0;
}

}  // namespace s2dump
