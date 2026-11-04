// SPDX-License-Identifier: GPL-3.0-or-later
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
    // The players' colours: the middle shade of each player's palette range.
    for (int p = 0; p < 7; ++p) playerColor_[static_cast<std::size_t>(p)] = assets.palette.colors[static_cast<std::size_t>(128 + 4 * p + 1)];
}

void Minimap::update(const World& world, int player, const Layers& layers) {
    layers_ = layers;
    if (!tex_ || world.width() != mapW_ || world.height() != mapH_) return;
    Bytes rgba = base_;
    for (int y = 0; y < mapH_; ++y)
        for (int x = 0; x < mapW_; ++x) {
            const NodePos p{x, y};
            u8* o = &rgba[static_cast<std::size_t>((y * mapW_ + x) * 4)];
            if (player >= 0 && !world.seen(p, player)) {
                o[0] = o[1] = o[2] = 0;
                continue;
            }
            const u8 owner = world.owner(p);
            const u16 obj = world.object(p);
            const bool built = (obj & 0xC000) == 0x4000 || (obj & 0xC000) == 0x8000;
            if (owner < 7 && layers.buildings && built) {
                const Rgb& c = playerColor_[owner];
                o[0] = c.r, o[1] = c.g, o[2] = c.b;
            } else if (layers.roads && world.roads(p) != 0) {
                o[0] = 200, o[1] = 184, o[2] = 150;
            } else if (owner < 7 && layers.territory) {
                const Rgb& c = playerColor_[owner];
                o[0] = static_cast<u8>((o[0] + c.r) / 2), o[1] = static_cast<u8>((o[1] + c.g) / 2), o[2] = static_cast<u8>((o[2] + c.b) / 2);
            }
        }
    SDL_UpdateTexture(tex_, nullptr, rgba.data(), mapW_ * 4);
}

Minimap::~Minimap() {
    if (tex_) SDL_DestroyTexture(tex_);
}

void Minimap::draw(const SDL_FRect& area, const SDL_FRect& view) {
    // The part shown: all of it, or zoomed half of it around the view.
    const float z = layers_.zoom ? 2.0f : 1.0f;
    src_ = {0, 0, static_cast<float>(mapW_), static_cast<float>(mapH_)};
    if (layers_.zoom) {
        src_.w /= z, src_.h /= z;
        src_.x = std::clamp(view.x + view.w / 2 - src_.w / 2, 0.0f, static_cast<float>(mapW_) - src_.w);
        src_.y = std::clamp(view.y + view.h / 2 - src_.h / 2, 0.0f, static_cast<float>(mapH_) - src_.h);
    }
    // A node row is half as tall as a node column is wide.
    float aspect = src_.w * 2 / src_.h;
    float w = area.w, h = area.w / aspect;
    if (h > area.h) h = area.h, w = h * aspect;
    lastDst_ = {area.x + (area.w - w) / 2, area.y + (area.h - h) / 2, w, h};
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderFillRect(renderer_, &area);
    SDL_RenderTexture(renderer_, tex_, &src_, &lastDst_);

    // View outline, drawn in up to 4 pieces so it wraps around the edges.
    float sx = lastDst_.w / src_.w, sy = lastDst_.h / src_.h;
    SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 255);
    auto wrap = [](float v, int m) {
        float fm = static_cast<float>(m);
        while (v < 0) v += fm;
        while (v >= fm) v -= fm;
        return v;
    };
    float vx = wrap(view.x, mapW_), vy = wrap(view.y, mapH_);
    SDL_Rect clip{static_cast<int>(lastDst_.x), static_cast<int>(lastDst_.y), static_cast<int>(lastDst_.w), static_cast<int>(lastDst_.h)};
    SDL_SetRenderClipRect(renderer_, &clip);
    for (int ox = 0; ox <= 1; ++ox)
        for (int oy = 0; oy <= 1; ++oy) {
            SDL_FRect r{lastDst_.x + (vx - static_cast<float>(ox * mapW_) - src_.x) * sx,
                        lastDst_.y + (vy - static_cast<float>(oy * mapH_) - src_.y) * sy, view.w * sx, view.h * sy};
            SDL_RenderRect(renderer_, &r);
        }
    SDL_SetRenderClipRect(renderer_, nullptr);
}

std::optional<SDL_FPoint> Minimap::nodeAt(float sx, float sy) const {
    if (sx < lastDst_.x || sy < lastDst_.y || sx >= lastDst_.x + lastDst_.w || sy >= lastDst_.y + lastDst_.h)
        return std::nullopt;
    return SDL_FPoint{src_.x + (sx - lastDst_.x) / lastDst_.w * src_.w, src_.y + (sy - lastDst_.y) / lastDst_.h * src_.h};
}

}  // namespace s2
