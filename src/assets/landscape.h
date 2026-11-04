// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/vfs.h"
#include "formats/archive.h"
#include "formats/iff.h"

#include <array>

namespace s2 {

// Everything that depends on the map's landscape set (greenland/wasteland/winter).
struct LandscapeAssets {
    int landscape = 0;
    Palette palette;
    std::vector<ColorRange> paletteRanges;  // color cycling (water, lava)
    IffImage textures;     // 256x256 terrain atlas
    ItemArchive objects;   // trees, granite, decorations, flags...
};

struct LandscapeFiles {
    const char* palette;
    const char* textures;
    const char* objects;
};

LandscapeFiles landscapeFiles(int landscape);

// Nation sprite archives (flags, military buildings, ...) in the game's order:
// Roman, Viking, Japanese, African. Winter maps use the W<NATION>_Z variants.
constexpr int kNations = 4;
std::array<ItemArchive, kNations> loadNationSprites(const Vfs& vfs, int landscape);
LandscapeAssets loadLandscape(const Vfs& vfs, int landscape);

}  // namespace s2
