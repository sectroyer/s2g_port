#include "render/minimap.h"

#include "render/sprite_cache.h"
#include "world/map_objects.h"
#include "world/terrain.h"

#include <algorithm>
#include <array>

namespace s2 {

namespace {

// Average colour of the texture region a terrain's upward triangle uses.
Rgb averageTileColor(const LandscapeAssets& a, const TerrainInfo& t) {
    int u0 = 255, v0 = 255, u1 = 0, v1 = 0;
    for (const TexCoord& c : t.up) {
        u0 = std::min(u0, c.u >> 8), v0 = std::min(v0, c.v >> 8);
        u1 = std::max(u1, c.u >> 8), v1 = std::max(v1, c.v >> 8);
    }
    const IffImage& img = a.textures;
    long sum[3] = {0, 0, 0}, n = 0;
    // Sample the middle half of the bounding box, which lies inside the triangle.
    int du = (u1 - u0) / 4, dv = (v1 - v0) / 4;
    for (int y = v0 + dv; y <= v1 - dv && y < img.height; ++y)
        for (int x = u0 + du; x <= u1 - du && x < img.width; ++x) {
            const Rgb& c = a.palette.colors[img.pixels[static_cast<std::size_t>(y * img.width + x)]];
            sum[0] += c.r, sum[1] += c.g, sum[2] += c.b, ++n;
        }
    if (n == 0) return {};
    return {static_cast<u8>(sum[0] / n), static_cast<u8>(sum[1] / n), static_cast<u8>(sum[2] / n)};
}

}  // namespace

Minimap::Minimap(SDL_Renderer* renderer, const MapFile& map, const LandscapeAssets& assets)
    : renderer_(renderer), mapW_(map.width), mapH_(map.height) {
    std::array<Rgb, 64> colors{};
    for (int id = 0; id < 64; ++id) colors[static_cast<std::size_t>(id)] = averageTileColor(assets, terrainInfo(static_cast<u8>(id)));

    Bytes rgba(static_cast<std::size_t>(map.width * map.height) * 4);
    for (int y = 0; y < map.height; ++y)
        for (int x = 0; x < map.width; ++x) {
            const Rgb& c = colors[map.at(MapFile::TerrainRsu, x, y) & kTerrainIdMask];
            int shade = map.at(MapFile::Shading, x, y);
            int mul = 60 + shade * 40 / 64;  // gentler than the terrain lighting
            MapObject obj = decodeMapObject(map.at(MapFile::ObjectIndex, x, y), map.at(MapFile::ObjectType, x, y));
            if (obj.kind == MapObjectKind::Tree) mul = mul * 2 / 3;
            auto ch = [&](u8 v) { return static_cast<u8>(std::min(255, v * mul / 100)); };
            u8* o = &rgba[static_cast<std::size_t>((y * map.width + x) * 4)];
            o[0] = ch(c.r), o[1] = ch(c.g), o[2] = ch(c.b), o[3] = 255;
        }
    tex_ = createRgbaTexture(renderer, map.width, map.height, rgba);
    SDL_SetTextureBlendMode(tex_, SDL_BLENDMODE_NONE);
    base_ = std::move(rgba);
}

void Minimap::applyFog(const World& world, int player) {
    if (!tex_ || world.width() != mapW_ || world.height() != mapH_) return;
    Bytes rgba = base_;
    for (int y = 0; y < mapH_; ++y)
        for (int x = 0; x < mapW_; ++x)
            if (!world.seen({x, y}, player)) {
                u8* o = &rgba[static_cast<std::size_t>((y * mapW_ + x) * 4)];
                o[0] = o[1] = o[2] = 0;
            }
    SDL_UpdateTexture(tex_, nullptr, rgba.data(), mapW_ * 4);
}

Minimap::~Minimap() {
    if (tex_) SDL_DestroyTexture(tex_);
}

void Minimap::draw(const SDL_FRect& area, const SDL_FRect& view) {
    // A node row is half as tall as a node column is wide.
    float aspect = static_cast<float>(mapW_ * 2) / static_cast<float>(mapH_);
    float w = area.w, h = area.w / aspect;
    if (h > area.h) h = area.h, w = h * aspect;
    lastDst_ = {area.x + area.w - w, area.y, w, h};
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_FRect frame{lastDst_.x - 2, lastDst_.y - 2, lastDst_.w + 4, lastDst_.h + 4};
    SDL_RenderFillRect(renderer_, &frame);
    SDL_RenderTexture(renderer_, tex_, nullptr, &lastDst_);

    // View outline, drawn in up to 4 pieces so it wraps around the edges.
    float sx = lastDst_.w / static_cast<float>(mapW_), sy = lastDst_.h / static_cast<float>(mapH_);
    SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 255);
    auto wrap = [](float v, int m) {
        float fm = static_cast<float>(m);
        while (v < 0) v += fm;
        while (v >= fm) v -= fm;
        return v;
    };
    float vx = wrap(view.x, mapW_), vy = wrap(view.y, mapH_);
    for (int ox = 0; ox <= 1; ++ox)
        for (int oy = 0; oy <= 1; ++oy) {
            SDL_FRect r{lastDst_.x + (vx - static_cast<float>(ox * mapW_)) * sx,
                        lastDst_.y + (vy - static_cast<float>(oy * mapH_)) * sy, view.w * sx, view.h * sy};
            SDL_Rect clip{static_cast<int>(lastDst_.x), static_cast<int>(lastDst_.y), static_cast<int>(lastDst_.w),
                          static_cast<int>(lastDst_.h)};
            SDL_SetRenderClipRect(renderer_, &clip);
            SDL_RenderRect(renderer_, &r);
        }
    SDL_SetRenderClipRect(renderer_, nullptr);
}

std::optional<SDL_FPoint> Minimap::nodeAt(float sx, float sy) const {
    if (sx < lastDst_.x || sy < lastDst_.y || sx >= lastDst_.x + lastDst_.w || sy >= lastDst_.y + lastDst_.h)
        return std::nullopt;
    return SDL_FPoint{(sx - lastDst_.x) / lastDst_.w * static_cast<float>(mapW_),
                      (sy - lastDst_.y) / lastDst_.h * static_cast<float>(mapH_)};
}

}  // namespace s2
