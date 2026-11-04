// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/archive.h"

#include <SDL3/SDL.h>

#include <unordered_map>

namespace s2 {

struct Sprite {
    SDL_Texture* texture = nullptr;
    int width = 0, height = 0;
    int nx = 0, ny = 0;  // hotspot
    bool shadow = false;  // decoded from a shadow bitmap
};

// Lazily uploads bitmaps of an archive to GPU textures.
class SpriteCache {
public:
    SpriteCache(SDL_Renderer* renderer, const ItemArchive& archive, const Palette& palette);
    ~SpriteCache();
    SpriteCache(const SpriteCache&) = delete;
    SpriteCache& operator=(const SpriteCache&) = delete;

    // nullptr if the slot holds no bitmap.
    const Sprite* get(int index, int playerColorBase = 128);

private:
    SDL_Renderer* renderer_;
    const ItemArchive& archive_;
    Palette palette_;
    std::unordered_map<long long, Sprite> sprites_;
};

// Creates a static RGBA texture (nearest-neighbor sampling).
SDL_Texture* createRgbaTexture(SDL_Renderer* renderer, int w, int h, const Bytes& rgba);

}  // namespace s2
