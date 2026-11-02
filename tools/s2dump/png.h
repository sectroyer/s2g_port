#pragma once

#include "formats/bitmap.h"

#include <filesystem>

namespace s2dump {

// Player color ramp start used for previews (first player).
constexpr int kPreviewPlayerColor = 128;

std::vector<s2::u8> bitmapToRgba(const s2::Bitmap& b, const s2::Palette& pal);
std::vector<s2::u8> indexedToRgba(const s2::Bytes& px, const s2::Palette& pal);
bool writePng(const std::filesystem::path& path, int w, int h, const std::vector<s2::u8>& rgba);

}  // namespace s2dump
