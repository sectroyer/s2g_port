// SPDX-License-Identifier: GPL-3.0-or-later
#include "assets/landscape.h"

namespace s2 {

LandscapeFiles landscapeFiles(int landscape) {
    switch (landscape) {
        case 1: return {"GFX/PALETTE/PAL6.BBM", "GFX/TEXTURES/TEX6.LBM", "DATA/MAP_1_Z.LST"};
        case 2: return {"GFX/PALETTE/PAL7.BBM", "GFX/TEXTURES/TEX7.LBM", "DATA/MAP_2_Z.LST"};
        default: return {"GFX/PALETTE/PAL5.BBM", "GFX/TEXTURES/TEX5.LBM", "DATA/MAP_0_Z.LST"};
    }
}

LandscapeAssets loadLandscape(const Vfs& vfs, int landscape) {
    LandscapeFiles f = landscapeFiles(landscape);
    LandscapeAssets a;
    a.landscape = landscape;
    IffImage pal = parseIff(vfs.read(f.palette));
    if (!pal.palette) throw FormatError(std::string(f.palette) + ": no palette");
    a.palette = *pal.palette;
    a.paletteRanges = pal.colorRanges;
    a.textures = parseIff(vfs.read(f.textures));
    a.objects = parseLst(vfs.read(f.objects));
    return a;
}

std::array<ItemArchive, kNations> loadNationSprites(const Vfs& vfs, int landscape) {
    static constexpr const char* kNames[kNations] = {"ROM", "VIK", "JAP", "AFR"};
    std::array<ItemArchive, kNations> out;
    for (int i = 0; i < kNations; ++i) {
        std::string file = std::string("DATA/MBOB/") + (landscape == 2 ? "W" : "") + kNames[i] + "_Z.LST";
        out[static_cast<std::size_t>(i)] = parseLst(vfs.read(file));
    }
    return out;
}

}  // namespace s2
