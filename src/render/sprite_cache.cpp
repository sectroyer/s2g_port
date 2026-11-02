#include "render/sprite_cache.h"

#include "assets/rgba.h"

namespace s2 {

SDL_Texture* createRgbaTexture(SDL_Renderer* renderer, int w, int h, const Bytes& rgba) {
    if (w <= 0 || h <= 0) return nullptr;
    SDL_Texture* tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!tex) return nullptr;
    SDL_UpdateTexture(tex, nullptr, rgba.data(), w * 4);
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    return tex;
}

SpriteCache::SpriteCache(SDL_Renderer* renderer, const ItemArchive& archive, const Palette& palette)
    : renderer_(renderer), archive_(archive), palette_(palette) {}

SpriteCache::~SpriteCache() {
    for (auto& [i, s] : sprites_)
        if (s.texture) SDL_DestroyTexture(s.texture);
}

const Sprite* SpriteCache::get(int index) {
    if (index < 0) return nullptr;
    auto it = sprites_.find(index);
    if (it == sprites_.end()) {
        Sprite s;
        if (const Bitmap* b = archive_.bitmap(static_cast<std::size_t>(index))) {
            s.texture = createRgbaTexture(renderer_, b->width, b->height, bitmapToRgba(*b, palette_));
            s.width = b->width;
            s.height = b->height;
            s.nx = b->nx;
            s.ny = b->ny;
            s.shadow = b->source == ItemType::BitmapShadow;
        }
        it = sprites_.emplace(index, s).first;
    }
    return it->second.texture ? &it->second : nullptr;
}

}  // namespace s2
