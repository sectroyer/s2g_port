// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/map_view.h"

#include "core/exe_tables.h"

#include "sim/animals.h"
#include "sim/game.h"

#include "assets/rgba.h"
#include "sim/build_quality.h"
#include "sim/roads.h"
#include "world/map_objects.h"
#include "world/terrain.h"

#include <algorithm>
#include <cmath>

namespace s2 {

namespace {

constexpr float kMinZoom = 0.25f;
constexpr float kMaxZoom = 6.0f;
constexpr int kAtlasSize = 256;
// Shading layer: 64 = neutral (identity row of GOURAUD.DAT). Brightness curve
// measured from that table: 0.485 at 0, 1.0 at 64, 1.366 at 128. Vertex colors
// carry brightness/2; the renderer's color scale doubles it back so values
// above neutral can brighten.
constexpr float kColorScale = 2.0f;

float shadeBrightness(int shade) {
    if (shade <= 64) return 0.485f + 0.00805f * static_cast<float>(shade);
    return 1.0f + 0.00572f * static_cast<float>(std::min(shade, 128) - 64);
}
// Extra node rows drawn above/below the screen to cover altitude displacement.
constexpr int kAltitudeMarginRows = 12;
constexpr std::uint64_t kTreeFrameMs = 140;

int floorDiv(int a, int b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); }

}  // namespace

MapView::MapView(SDL_Renderer* renderer, const World& world, const LandscapeAssets& assets,
                 const RoadNetwork* network, NationSprites nations)
    : renderer_(renderer), world_(world), network_(network), nations_(nations), textures_(assets.textures),
      landscape_(assets.landscape) {
    spritePalette_ = assets.palette;
    for (std::size_t i = 0; i < nations_.archives.size(); ++i)
        if (nations_.archives[i]) nationCaches_[i] = std::make_unique<SpriteCache>(renderer, *nations_.archives[i], assets.palette);
    // The landscape palette carries the color-cycling ranges (water, lava).
    basePalette_ = assets.palette;
    colorRanges_ = assets.paletteRanges;
    const IffImage& t = assets.textures;
    terrainTex_ = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, t.width, t.height);
    SDL_SetTextureScaleMode(terrainTex_, SDL_SCALEMODE_NEAREST);
    updateTerrainTexture(0);
    sprites_ = std::make_unique<SpriteCache>(renderer, assets.objects, assets.palette);
}

void MapView::updateTerrainTexture(std::uint64_t timeMs) {
    Palette pal = cyclePalette(basePalette_, colorRanges_, timeMs);
    if (terrainUploaded_ && pal.colors == lastPalette_.colors) return;
    lastPalette_ = pal;
    terrainUploaded_ = true;
    rgba_ = indexedToRgba(textures_.pixels, pal);
    for (std::size_t i = 0; i < textures_.pixels.size(); ++i)
        if (textures_.pixels[i] == 0) rgba_[i * 4 + 3] = 0;  // transparent in edge/road strips
    SDL_UpdateTexture(terrainTex_, nullptr, rgba_.data(), textures_.width * 4);
}

MapView::~MapView() {
    for (auto& [k, sp] : bobCache_)
        if (sp.texture) SDL_DestroyTexture(sp.texture);
    if (terrainTex_) SDL_DestroyTexture(terrainTex_);
}

int MapView::wrapX(int x) const { return ((x % world_.width()) + world_.width()) % world_.width(); }
int MapView::wrapY(int y) const { return ((y % world_.height()) + world_.height()) % world_.height(); }

SDL_FPoint MapView::nodePos(int x, int y) const {
    int alt = world_.altitude({wrapX(x), wrapY(y)});
    float px = static_cast<float>(x * geom::kTriangleWidth + ((y & 1) ? geom::kTriangleWidth / 2 : 0));
    float py = static_cast<float>(y * geom::kTriangleHeight - alt * geom::kHeightFactor);
    return {px, py};
}

// A position on the map moved by whole map sizes to where the camera sees
// it (the camera stays within one map size, the map repeats after it).
SDL_FPoint MapView::nearCamera(SDL_FPoint p) const {
    const float worldW = static_cast<float>(world_.width() * geom::kTriangleWidth);
    const float worldH = static_cast<float>(world_.height() * geom::kTriangleHeight);
    constexpr float kMargin = 4 * geom::kTriangleWidth;
    if (p.x < camX_ - kMargin) p.x += worldW;
    if (p.y < camY_ - kMargin) p.y += worldH;
    return p;
}

void MapView::scrollBy(float dx, float dy) {
    camX_ += dx / zoom_;
    camY_ += dy / zoom_;
    float worldW = static_cast<float>(world_.width() * geom::kTriangleWidth);
    float worldH = static_cast<float>(world_.height() * geom::kTriangleHeight);
    camX_ = std::fmod(std::fmod(camX_, worldW) + worldW, worldW);
    camY_ = std::fmod(std::fmod(camY_, worldH) + worldH, worldH);
}

void MapView::centerOnNode(int x, int y) {
    SDL_FPoint p = nodePos(x, y);
    camX_ = p.x;
    camY_ = p.y;
}

void MapView::centerScreenOn(float nodeX, float nodeY, int screenW, int screenH) {
    camX_ = nodeX * geom::kTriangleWidth - static_cast<float>(screenW) / 2 / zoom_;
    camY_ = nodeY * geom::kTriangleHeight - static_cast<float>(screenH) / 2 / zoom_;
    scrollBy(0, 0);
}

void MapView::setCamera(SDL_FPoint c) {
    camX_ = c.x, camY_ = c.y;
    scrollBy(0, 0);
}

SDL_FPoint MapView::screenOf(NodePos n) const {
    const SDL_FPoint p = nearCamera(nodePos(n.x, n.y));
    return {(p.x - camX_) * zoom_, (p.y - camY_) * zoom_};
}

SDL_FRect MapView::viewInNodes(int screenW, int screenH) const {
    return {camX_ / geom::kTriangleWidth, camY_ / geom::kTriangleHeight,
            static_cast<float>(screenW) / zoom_ / geom::kTriangleWidth,
            static_cast<float>(screenH) / zoom_ / geom::kTriangleHeight};
}

void MapView::setZoom(float z) { zoom_ = std::clamp(z, kMinZoom, kMaxZoom); }

void MapView::zoomAt(float factor, float sx, float sy) {
    float wx = camX_ + sx / zoom_, wy = camY_ + sy / zoom_;
    setZoom(zoom_ * factor);
    camX_ = wx - sx / zoom_;
    camY_ = wy - sy / zoom_;
    scrollBy(0, 0);
}

void MapView::draw(int screenW, int screenH, std::uint64_t timeMs) {
    float viewW = static_cast<float>(screenW) / zoom_, viewH = static_cast<float>(screenH) / zoom_;
    int x0 = floorDiv(static_cast<int>(camX_), geom::kTriangleWidth) - 1;
    int x1 = floorDiv(static_cast<int>(camX_ + viewW), geom::kTriangleWidth) + 1;
    int y0 = floorDiv(static_cast<int>(camY_), geom::kTriangleHeight) - 2;
    int y1 = floorDiv(static_cast<int>(camY_ + viewH), geom::kTriangleHeight) + kAltitudeMarginRows;
    visible_ = {};
    updateTerrainTexture(timeMs);
    drawTerrain(x0, y0, x1, y1);
    SDL_SetRenderColorScale(renderer_, kColorScale);
    collectPlanBits();
    drawRoads(x0, y0, x1, y1);
    SDL_SetRenderColorScale(renderer_, 1.0f);
    drawBorders(x0, y0, x1, y1);
    drawQuality(x0, y0, x1, y1);
    collectFigures();
    drawObjects(x0, y0, x1, y1, timeMs);
    drawShips();
    drawShots();
    drawRoadPlan();
}

SDL_Vertex MapView::vertex(int nx, int ny, float u, float v, bool unlit) const {
    SDL_FPoint p = nodePos(nx, ny);
    float shade = (unlit ? 1.0f : shadeBrightness(world_.shading({wrapX(nx), wrapY(ny)}))) / kColorScale;
    if (hidden(nx, ny)) shade = 0;  // not seen yet: black
    SDL_Vertex vx;
    vx.position = {(p.x - camX_) * zoom_, (p.y - camY_) * zoom_};
    vx.color = {shade, shade, shade, 1.0f};
    vx.tex_coord = {u / kAtlasSize, v / kAtlasSize};
    return vx;
}

namespace {

constexpr float kFixed = 256.0f;  // texture coordinates are 8.8 fixed point

struct NodeRef {
    int x, y;
};

// Corners of the two triangles owned by node (x, y), in the order the terrain
// table's texture coordinates use. Odd rows are shifted right by half a triangle.
struct NodeTriangles {
    NodeRef up[3];    // node, bottom-right, bottom-left
    NodeRef down[3];  // node, right, bottom-right
};

NodeTriangles trianglesOf(int x, int y) {
    int blX = (y & 1) ? x : x - 1;
    return {{{x, y}, {blX + 1, y + 1}, {blX, y + 1}}, {{x, y}, {x + 1, y}, {blX + 1, y + 1}}};
}

// Node whose upward triangle has (x, y) as its bottom-left corner.
NodeRef topRightOf(int x, int y) { return {(y & 1) ? x + 1 : x, y - 1}; }

}  // namespace

void MapView::drawTerrain(int x0, int y0, int x1, int y1) {
    verts_.clear();
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            NodeTriangles t = trianglesOf(x, y);
            int wx = wrapX(x), wy = wrapY(y);
            const TerrainInfo& up = terrainInfo(world_.terrainUp({wx, wy}));
            for (int i = 0; i < 3; ++i)
                verts_.push_back(vertex(t.up[i].x, t.up[i].y, up.up[i].u / kFixed, up.up[i].v / kFixed, up.unlit));
            const TerrainInfo& down = terrainInfo(world_.terrainDown({wx, wy}));
            // Water triangles (terrain groups 7 and 8) for the wave sounds.
            visible_.water += (up.group == 7 || up.group == 8) + (down.group == 7 || down.group == 8);
            for (int i = 0; i < 3; ++i)
                verts_.push_back(vertex(t.down[i].x, t.down[i].y, down.down[i].u / kFixed, down.down[i].v / kFixed, down.unlit));
        }
    }
    SDL_SetRenderColorScale(renderer_, kColorScale);
    SDL_SetTextureBlendMode(terrainTex_, SDL_BLENDMODE_NONE);
    SDL_RenderGeometry(renderer_, terrainTex_, verts_.data(), static_cast<int>(verts_.size()), nullptr, 0);
    drawEdges(x0, y0, x1, y1);
    SDL_SetRenderColorScale(renderer_, 1.0f);
}

// Each triangle looks at its three neighbours. A neighbour with a different
// terrain draws its edge strip into this triangle (unless the terrain groups
// rule it out, see neighbourEdgeOverlays): a triangle from the shared edge,
// where the strip is solid, to this triangle's centre, where it fades out.
void MapView::drawEdges(int x0, int y0, int x1, int y1) {
    verts_.clear();
    auto terrainAt = [&](bool up, NodeRef n) { return up ? world_.terrainUp({wrapX(n.x), wrapY(n.y)}) : world_.terrainDown({wrapX(n.x), wrapY(n.y)}); };
    auto strip = [&](u8 self, u8 neighbour, NodeRef a, NodeRef b, const NodeRef (&tri)[3]) {
        if (!neighbourEdgeOverlays(landscape_, self, neighbour)) return;
        int style = terrainInfo(neighbour).edge[landscape_];
        if (style < 0 || style >= kEdgeStyles) return;
        bool unlit = style == kEdgeStyleUnlit;
        auto top = static_cast<float>(kEdgeStripY0 + kEdgeStripH * style);
        SDL_Vertex va = vertex(a.x, a.y, kEdgeStripX, top, unlit);
        SDL_Vertex vb = vertex(b.x, b.y, kEdgeStripX + kEdgeStripW - 1, top, unlit);
        SDL_Vertex corners[3];
        for (int i = 0; i < 3; ++i) corners[i] = vertex(tri[i].x, tri[i].y, 0, 0, unlit);
        SDL_Vertex vc;
        vc.position = {(corners[0].position.x + corners[1].position.x + corners[2].position.x) / 3,
                       (corners[0].position.y + corners[1].position.y + corners[2].position.y) / 3};
        float c = (corners[0].color.r + corners[1].color.r + corners[2].color.r) / 3;
        vc.color = {c, c, c, 1.0f};
        vc.tex_coord = {(kEdgeStripX + kEdgeStripW / 2.0f) / kAtlasSize, (top + kEdgeStripH - 1) / kAtlasSize};
        // Widen by one original pixel across the shared edge so no gap shows
        // between the strip and the neighbouring triangle.
        for (SDL_Vertex* v : {&va, &vb}) {
            float dx = v->position.x - vc.position.x, dy = v->position.y - vc.position.y;
            float len = std::sqrt(dx * dx + dy * dy);
            if (len > 0) v->position.x += dx / len * zoom_, v->position.y += dy / len * zoom_;
        }
        verts_.push_back(va);
        verts_.push_back(vb);
        verts_.push_back(vc);
    };
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            NodeTriangles t = trianglesOf(x, y);
            NodeRef node{x, y};
            u8 up = terrainAt(true, node);
            u8 down = terrainAt(false, node);
            // Upward triangle: edges node-BR, BR-BL, BL-node.
            strip(up, down, t.up[0], t.up[1], t.up);
            strip(up, terrainAt(false, t.up[2]), t.up[1], t.up[2], t.up);
            strip(up, terrainAt(false, NodeRef{x - 1, y}), t.up[2], t.up[0], t.up);
            // Downward triangle: edges node-R, R-BR, BR-node.
            strip(down, terrainAt(true, topRightOf(x, y)), t.down[0], t.down[1], t.down);
            strip(down, terrainAt(true, NodeRef{x + 1, y}), t.down[1], t.down[2], t.down);
            strip(down, up, t.down[2], t.down[0], t.down);
        }
    }
    SDL_SetTextureBlendMode(terrainTex_, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(renderer_, terrainTex_, verts_.data(), static_cast<int>(verts_.size()), nullptr, 0);
}

void MapView::drawObjects(int x0, int y0, int x1, int y1, std::uint64_t timeMs) {
    int animFrame = static_cast<int>(timeMs / kTreeFrameMs);
    animFrame_ = animFrame;
    auto blit = [&](const Sprite* s, SDL_FPoint p) {
        if (!s) return;
        SDL_FRect dst{(p.x - static_cast<float>(s->nx) - camX_) * zoom_, (p.y - static_cast<float>(s->ny) - camY_) * zoom_,
                      static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
        SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
    };
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            if (hidden(x, y)) continue;
            int wx = wrapX(x), wy = wrapY(y);
            u16 word = world_.object({wx, wy});
            if ((word & 0xC000) == kObjectBuilding) {
                drawBuilding(word & 0x3FFF, nodePos(x, y));
                continue;
            }
            if ((word & 0xC000) == 0x8000) {
                if (network_)
                    if (auto f = network_->flagAt({wx, wy})) drawFlag(*f, nodePos(x, y), animFrame);
                continue;
            }
            if ((word & 0xFC00) == 0xE400) {
                drawHull(word, nodePos(x, y));
                continue;
            }
            MapObject obj = decodeMapObject(static_cast<u8>(word & 0xFF), static_cast<u8>(word >> 8));
            if (obj.kind == MapObjectKind::None) continue;
            if (obj.kind == MapObjectKind::Tree) ++visible_.trees;
            // Desynchronize trees a little so a forest doesn't sway in lockstep.
            MapObjectSprite ms = mapObjectSprite(obj, animFrame + wx * 3 + wy * 5);
            if (obj.kind == MapObjectKind::Fire && ((animFrame + wx * 3 + wy * 5) & 7) == 0) ++visible_.fires;
            SpriteCache* cache = sprites_.get();
            if (ms.sprite.archive == SpriteArchive::Mission)
                cache = ms.sprite.missionSet >= 0 && ms.sprite.missionSet < 6 ? missionSprites_[static_cast<std::size_t>(ms.sprite.missionSet)].get() : nullptr;
            else if (ms.sprite.archive != SpriteArchive::Map)
                continue;
            if (!cache) continue;
            SDL_FPoint p = nodePos(x, y);
            // Shadow slots are a convention, not a rule: check it really is a shadow.
            const Sprite* shadow = cache->get(ms.shadow.index);
            if (shadow && shadow->shadow) blit(shadow, p);
            blit(cache->get(ms.sprite.index), p);
        }
        // The row's figures, over its objects and under the next rows'.
        if (auto it = rowFigures_.find(wrapY(y)); it != rowFigures_.end())
            for (u16 i : it->second) drawFigure(figures_->all()[i]);
    }
}

void MapView::drawRoads(int x0, int y0, int x1, int y1) {
    // Road quads as the original draws them: from the node to its E/SE/SW
    // neighbour, widened by a few pixels, using the atlas road strips (row
    // 16 * (type - 1), or 160 when the node's mountain-road bit is set), plus a
    // small patch on every node a road touches. Sea routes are drawn unlit.
    verts_.clear();
    constexpr float kU0 = 192.5f, kU1 = 239.5f, kPatchU0 = 240.5f, kPatchU1 = 254.5f;
    auto light = [&](int nx, int ny, bool unlit) {
        if (hidden(nx, ny)) return 0.0f;
        return (unlit ? 1.0f : shadeBrightness(world_.shading({wrapX(nx), wrapY(ny)}))) / kColorScale;
    };
    auto pushQuad = [&](const SDL_FPoint (&pts)[4], const float (&lit)[4], float v0, float u0, float u1, float vSpan) {
        const float uv[4][2] = {{u0, v0 + 0.5f}, {u0, v0 + vSpan}, {u1, v0 + vSpan}, {u1, v0 + 0.5f}};
        SDL_Vertex q[4];
        for (int i = 0; i < 4; ++i) {
            q[i].position = {(pts[i].x - camX_) * zoom_, (pts[i].y - camY_) * zoom_};
            q[i].color = {lit[i], lit[i], lit[i], 1.0f};
            q[i].tex_coord = {uv[i][0] / kAtlasSize, uv[i][1] / kAtlasSize};
        }
        for (int i : {0, 1, 2, 0, 2, 3}) verts_.push_back(q[i]);
    };
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            NodePos w{wrapX(x), wrapY(y)};
            u8 bits = world_.roads(w);
            if (!planBits_.empty())
                if (auto it = planBits_.find(static_cast<std::size_t>(w.y) * static_cast<std::size_t>(world_.width()) + static_cast<std::size_t>(w.x)); it != planBits_.end())
                    bits |= it->second;
            if (!bits) continue;
            bool mountain = (world_.terrainDown(w) & 0x40) != 0;
            auto row = [&](int type) { return static_cast<float>(16 * ((mountain ? 11 : type) - 1)); };
            SDL_FPoint n = nodePos(x, y);
            int blX = (y & 1) ? x : x - 1;
            struct Seg {
                int shift, tx, ty;
            };
            const Seg segs[3] = {{0, x + 1, y}, {2, blX + 1, y + 1}, {4, blX, y + 1}};
            for (int k = 0; k < 3; ++k) {
                int type = (bits >> segs[k].shift) & 3;
                if (!type) continue;
                bool unlit = type == 3;
                SDL_FPoint t = nodePos(segs[k].tx, segs[k].ty);
                float ln = light(x, y, unlit), lt = light(segs[k].tx, segs[k].ty, unlit);
                const float lit[4] = {ln, ln, lt, lt};
                if (k == 0) {
                    const SDL_FPoint pts[4] = {{n.x - 3, n.y + 3}, {n.x - 3, n.y - 3}, {t.x + 3, t.y - 3}, {t.x + 3, t.y + 3}};
                    pushQuad(pts, lit, row(type), kU0, kU1, 15.5f);
                } else if (k == 1) {
                    const SDL_FPoint pts[4] = {{n.x - 5, n.y}, {n.x, n.y - 5}, {t.x + 5, t.y}, {t.x, t.y + 5}};
                    pushQuad(pts, lit, row(type), kU0, kU1, 15.5f);
                } else {
                    const SDL_FPoint pts[4] = {{n.x, n.y - 5}, {n.x + 5, n.y}, {t.x, t.y + 5}, {t.x - 5, t.y}};
                    pushQuad(pts, lit, row(type), kU0, kU1, 15.5f);
                }
            }
            int nodeType = bits >> 6;
            if (nodeType) {
                float ln = light(x, y, nodeType == 3);
                const float lit[4] = {ln, ln, ln, ln};
                const SDL_FPoint pts[4] = {{n.x - 3, n.y - 3}, {n.x - 3, n.y + 3}, {n.x + 3, n.y + 3}, {n.x + 3, n.y - 3}};
                pushQuad(pts, lit, row(nodeType), kPatchU0, kPatchU1, 14.5f);
            }
        }
    SDL_SetTextureBlendMode(terrainTex_, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(renderer_, terrainTex_, verts_.data(), static_cast<int>(verts_.size()), nullptr, 0);
}

void MapView::drawFlag(u16 flagId, SDL_FPoint p, int animFrame) {
    const Flag* f = network_ ? network_->flag(flagId) : nullptr;
    if (!f) return;
    int nation = playerNation_[static_cast<std::size_t>(f->player % 7)] & 3;
    SpriteCache* cache = nationCaches_[static_cast<std::size_t>(nation)].get();
    if (!cache) return;
    // Flag sprites 100..107 (type 2: 120.., type 3: 140..), shadows 10 later;
    // frame = (flag id + animation counter) & 7.
    int frame = ((flagId & 7) + animFrame) & 7;
    const int flagBase = f->type == 2 ? 120 : 100;
    auto blit = [&](const Sprite* s, SDL_FPoint at) {
        if (!s) return;
        SDL_FRect dst{(at.x - static_cast<float>(s->nx) - camX_) * zoom_, (at.y - static_cast<float>(s->ny) - camY_) * zoom_,
                      static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
        SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
    };
    const Sprite* shadow = cache->get(flagBase + 10 + frame);
    if (shadow && shadow->shadow) blit(shadow, p);
    blit(cache->get(flagBase + frame, kPlayerColorBase + 4 * (f->player % 7)), p);
    // Wares lying at the flag: map sprite 2200 + the ware's graphic, at the slot's offset.
    if (!wares_ || !sprites_) return;
    for (int i = 0; i < kFlagWareSlots; ++i) {
        u16 w = f->wares[static_cast<std::size_t>(i)];
        if (w == kNone || w >= wares_->size()) continue;
        blit(sprites_->get(2200 + wareGraphic((*wares_)[w].type)),
             {p.x + static_cast<float>(kFlagWareX[i]), p.y - static_cast<float>(kFlagWareY[i])});
    }
}

void MapView::drawQuality(int x0, int y0, int x1, int y1) {
    if (qualityPlayer_ < 0 || !sprites_) return;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            NodePos n{wrapX(x), wrapY(y)};
            if (world_.owner(n) != qualityPlayer_) continue;
            int q = world_.quality(n) & 7;
            if (q < 1 || q > 5) continue;
            // 50 flag, 51 hut, 52 house, 53 castle, 54 mine; 55 a harbour site (castle quality).
            const bool harbour = q == 4 && harbourSite_ && harbourSite_(n);
            const Sprite* s = sprites_->get(harbour ? 55 : 49 + q);
            if (!s || !s->texture) continue;
            SDL_FPoint p = nodePos(x, y);
            SDL_FRect dst{(p.x - static_cast<float>(s->nx) - camX_) * zoom_, (p.y - static_cast<float>(s->ny) - camY_) * zoom_,
                          static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
            SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
        }
}

void MapView::setMissionSprites(const std::array<const ItemArchive*, 6>& archives) {
    for (std::size_t i = 0; i < archives.size(); ++i)
        missionSprites_[i] = archives[i] ? std::make_unique<SpriteCache>(renderer_, *archives[i], spritePalette_) : nullptr;
}

void MapView::setShips(const std::vector<Ship>* ships, const ItemArchive* sprites) {
    ships_ = ships;
    shipSprites_ = sprites ? std::make_unique<SpriteCache>(renderer_, *sprites, spritePalette_) : nullptr;
}

// A ship being built: the stage's picture (BOOT_Z 24, 26, 28) with its shadow.
void MapView::drawHull(u16 object, SDL_FPoint p) {
    if (!shipSprites_) return;
    const int stage = std::min(2, object & 0x0F);
    for (int k = 1; k >= 0; --k) {
        const Sprite* s = shipSprites_->get(24 + 2 * stage + k);
        if (!s || !s->texture || (k == 1 && !s->shadow)) continue;
        SDL_FRect dst{(p.x - static_cast<float>(s->nx) - camX_) * zoom_, (p.y - static_cast<float>(s->ny) - camY_) * zoom_,
                      static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
        SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
    }
}

// Ships: BOOT_Z 2 * direction (E, SE, SW, W, NW, NE), +12 when loaded, each
// with its shadow next to it; sailing ones between two nodes.
void MapView::drawShips() {
    if (!ships_ || !shipSprites_) return;
    for (const Ship& sh : *ships_) {
        if (!sh.used || hidden(sh.pos.x, sh.pos.y)) continue;
        SDL_FPoint at = nodePos(sh.pos.x, sh.pos.y);
        if (sh.edgeLeft > 0) {
            const SDL_FPoint p0 = nodePos(sh.from.x, sh.from.y);
            float dx = p0.x - at.x, dy = p0.y - at.y;
            if (std::abs(dx) > geom::kTriangleWidth * 2 || std::abs(dy) > geom::kTriangleHeight * 8) dx = dy = 0;
            const float t = static_cast<float>(sh.edgeLeft) / 16.0f;
            at = {at.x + dx * t, at.y + dy * t};
        }
        at = nearCamera(at);
        {
            // On screen: the game creaks it now and then (sound 27, one time in 30).
            int ow = 0, oh = 0;
            SDL_GetCurrentRenderOutputSize(renderer_, &ow, &oh);
            const float sx = (at.x - camX_) * zoom_, sy = (at.y - camY_) * zoom_;
            if (sx >= 0 && sy >= 0 && sx < static_cast<float>(ow) && sy < static_cast<float>(oh)) ++visible_.ships;
        }
        const int base = 2 * ((sh.dir % 6) + (sh.load() > 0 ? 6 : 0));
        for (int k = 1; k >= 0; --k) {
            const Sprite* s = shipSprites_->get(base + k);
            if (!s || !s->texture || (k == 1 && !s->shadow)) continue;
            SDL_FRect dst{(at.x - static_cast<float>(s->nx) - camX_) * zoom_, (at.y - static_cast<float>(s->ny) - camY_) * zoom_,
                          static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
            SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
        }
    }
}

// A catapult's stone (the game's): after the swing it flies 48 steps in a
// straight line from above the catapult (by the way it turns, minus 6) to
// the target node; its shadow (map picture 3101) on that line, the stone
// (3100) up to 50 pixels above it in the middle. Where it lands, four steps
// of dust (3102..3105).
void MapView::drawShots() {
    if (!shots_ || !sprites_) return;
    static constexpr int kStartX[6] = {-7, -7, -7, -7, -10, 3}, kStartY[6] = {-37, -36, -36, -37, -37, -37};
    auto draw = [&](int item, SDL_FPoint at) {
        const Sprite* s = sprites_->get(item);
        if (!s || !s->texture) return;
        const SDL_FPoint p = nearCamera(at);
        SDL_FRect dst{(p.x - static_cast<float>(s->nx) - camX_) * zoom_, (p.y - static_cast<float>(s->ny) - camY_) * zoom_,
                      static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
        SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
    };
    // The way from the catapult to the target, the shorter way round the map.
    auto way = [&](const Game::Shot& sh, SDL_FPoint& a, float& dx, float& dy) {
        const int dir = Game::catapultTurn(sh.from, sh.target);
        a = nodePos(sh.from.x, sh.from.y);
        a.x += static_cast<float>(kStartX[dir]), a.y += static_cast<float>(kStartY[dir] - 6);
        const SDL_FPoint b = nodePos(sh.target.x, sh.target.y);
        dx = b.x - a.x, dy = b.y - a.y;
        const float worldW = static_cast<float>(world_.width() * geom::kTriangleWidth), worldH = static_cast<float>(world_.height() * geom::kTriangleHeight);
        if (dx > worldW / 2) dx -= worldW;
        if (dx < -worldW / 2) dx += worldW;
        if (dy > worldH / 2) dy -= worldH;
        if (dy < -worldH / 2) dy += worldH;
    };
    // Stones that landed since the last picture: their dust.
    for (const Game::Shot& old : lastShots_)
        if (old.lands <= step_ && std::none_of(shots_->begin(), shots_->end(), [&](const Game::Shot& n) {
                return n.lands == old.lands && n.from == old.from && n.target == old.target;
            }))
            landed_.push_back(old);
    lastShots_ = *shots_;
    std::erase_if(landed_, [&](const Game::Shot& sh) { return step_ >= sh.lands + 4 || step_ < sh.lands; });
    for (const Game::Shot& sh : landed_) draw(3102 + static_cast<int>(step_ - sh.lands), nodePos(sh.target.x, sh.target.y));
    for (const Game::Shot& sh : *shots_) {
        const int flight = Game::kShotFlight;
        const auto left = static_cast<std::int64_t>(sh.lands) - static_cast<std::int64_t>(step_);
        if (left > flight || left <= 0) continue;  // still swinging, or down
        const int t = flight - static_cast<int>(left);  // steps in the air
        SDL_FPoint a;
        float dx = 0, dy = 0;
        way(sh, a, dx, dy);
        const SDL_FPoint ground{a.x + dx * static_cast<float>(t) / static_cast<float>(flight), a.y + dy * static_cast<float>(t) / static_cast<float>(flight)};
        const int k = 24 - t;
        draw(3101, ground);
        draw(3100, {ground.x, ground.y - static_cast<float>(50 - 50 * k * k / 576)});
    }
}

void MapView::setWorkAnimations(const Animations* anims, const ItemArchive* pictures) {
    workAnims_ = anims;
    workPictures_ = pictures ? std::make_unique<SpriteCache>(renderer_, *pictures, spritePalette_) : nullptr;
}

// The planned road's segments, each stored at its west/north end like the
// road layer does.
void MapView::collectPlanBits() {
    planBits_.clear();
    if (!roadPlan_ || roadPlan_->size() < 2) return;
    for (std::size_t i = 0; i + 1 < roadPlan_->size(); ++i) {
        const NodePos a = (*roadPlan_)[i], b = (*roadPlan_)[i + 1];
        for (int d = 0; d < kDirections; ++d) {
            if (!(world_.neighbour(a, static_cast<Dir>(d)) == b)) continue;
            const Dir dir = static_cast<Dir>(d);
            const bool atA = dir == Dir::East || dir == Dir::SouthEast || dir == Dir::SouthWest;
            const NodePos at = atA ? a : b;
            const Dir stored = atA ? dir : opposite(dir);
            planBits_[static_cast<std::size_t>(at.y) * static_cast<std::size_t>(world_.width()) + static_cast<std::size_t>(at.x)] |=
                static_cast<u8>(1 << road_bits::shiftFor(stored));
            break;
        }
    }
}

// Around the end of a road being built, the game's markers: on each
// neighbour the road can go to, the slope (map 60 flat; 61..63 up and 64..66
// down by 1, 2, 3 or more), the way back (67) on the node it came from, a flag
// (20) where it can end at a flag of the player; the end itself (21).
void MapView::drawRoadPlan() {
    if (!roadPlan_ || roadPlan_->empty() || !sprites_) return;
    // Nodes are wrapped map coordinates; unwrap each next to the previous one.
    auto unwrap = [&](NodePos from, int ux, int uy, NodePos to) {
        int dx = to.x - from.x, dy = to.y - from.y;
        if (dx > world_.width() / 2) dx -= world_.width();
        if (dx < -world_.width() / 2) dx += world_.width();
        if (dy > world_.height() / 2) dy -= world_.height();
        if (dy < -world_.height() / 2) dy += world_.height();
        return std::pair<int, int>{ux + dx, uy + dy};
    };
    NodePos prev = roadPlan_->front();
    int ux = prev.x, uy = prev.y;
    for (const NodePos& n : *roadPlan_) {
        std::tie(ux, uy) = unwrap(prev, ux, uy, n);
        prev = n;
    }
    const NodePos end = roadPlan_->back();
    const NodePos back = roadPlan_->size() >= 2 ? (*roadPlan_)[roadPlan_->size() - 2] : NodePos{-1, -1};
    auto draw = [&](int index, SDL_FPoint p) {
        const Sprite* s = sprites_->get(index);
        if (!s || !s->texture) return;
        SDL_FRect dst{(p.x - static_cast<float>(s->nx) - camX_) * zoom_, (p.y - static_cast<float>(s->ny) - camY_) * zoom_,
                      static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
        SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
    };
    // Moved by whole map sizes to where the camera sees it, as everything else.
    const SDL_FPoint unwrapped = nodePos(ux, uy), pe = nearCamera(nodePos(end.x, end.y));
    const float shiftX = pe.x - unwrapped.x, shiftY = pe.y - unwrapped.y;
    const int player = world_.owner(end);
    for (int d = 0; d < kDirections; ++d) {
        const NodePos q = world_.neighbour(end, static_cast<Dir>(d));
        const auto [qx, qy] = unwrap(end, ux, uy, q);
        SDL_FPoint pq = nodePos(qx, qy);
        pq.x += shiftX, pq.y += shiftY;
        if (q == back) {
            draw(67, pq);
            continue;
        }
        if (world_.owner(q) != player || !landStepPossible(world_, end, static_cast<Dir>(d))) continue;
        if (std::find(roadPlan_->begin(), roadPlan_->end(), q) != roadPlan_->end()) continue;  // the road cannot cross itself
        const int delta = static_cast<int>(world_.altitude(q)) - static_cast<int>(world_.altitude(end));
        const int slope = delta == 0 ? 60 : delta > 0 ? 60 + std::min(delta, 3) : 63 + std::min(-delta, 3);
        if (isFlagOrBuildingAt(world_, q) && (world_.object(q) & 0xC000) == 0x8000) {
            // Ending at a flag: the slope halfway, the flag marker on it.
            draw(slope, {(pe.x + pq.x) / 2, (pe.y + pq.y) / 2});
            draw(20, pq);
        } else if (roadMayPass(world_, q)) {
            draw(slope, pq);
        }
    }
    draw(21, pe);
}

void MapView::setFigures(const Figures* f, const BobSet* jobs, const BobSet* carriers, const std::vector<Ware>* wares) {
    figures_ = f;
    jobsBob_ = jobs;
    carrierBob_ = carriers;
    wares_ = wares;
}

// The building a figure is at: on the step between its door and its flag
// (going in or coming out), or inside.
// A building's door: where settlers going in vanish and coming out appear,
// in pixels from its node (the nation's building records, imported from
// S2.EXE: bytes 2..5, two s16).
SDL_FPoint MapView::doorOffset(NodePos building) const {
    const u16 w = world_.object(building);
    if ((w & 0xC000) != kObjectBuilding || !buildings_ || (w & 0x3FFF) >= buildings_->size()) return {0, 0};
    const Building& b = (*buildings_)[w & 0x3FFF];
    const std::size_t rec = static_cast<std::size_t>(((playerNation_[static_cast<std::size_t>(b.player % 7)] & 3) * 32 + b.type % 32) * 36);
    auto spot16 = [&](std::size_t at) { return static_cast<float>(static_cast<std::int16_t>(exeTableU8(ExeTable::BuildingSpots, at) | exeTableU8(ExeTable::BuildingSpots, at + 1) << 8)); };
    return {spot16(rec + 2), spot16(rec + 4)};
}

std::optional<NodePos> MapView::atDoor(const Figure& f) const {
    if (f.job == FigureJob::Builder && f.state == FigureState::Building) return std::nullopt;  // in front of the site
    auto building = [&](NodePos n) { return (world_.object(n) & 0xC000) == kObjectBuilding; };
    if (building(f.pos)) return f.pos;
    if (f.walkDir && f.distance > 0) {
        const NodePos from = world_.neighbour(f.pos, static_cast<Dir>((static_cast<int>(*f.walkDir) + 3) % kDirections));
        if (building(from)) return from;
    }
    return std::nullopt;
}

// The figures, sorted for the object pass as the game draws them: by row,
// after that row's objects (a walking figure in the lower of its two rows),
// so that what stands in front of them covers them; those at a door with
// their building.
void MapView::collectFigures() {
    doorsOpen_.clear();
    workersOut_.clear();
    rowFigures_.clear();
    if (!figures_ || !jobsBob_) return;
    const auto& all = figures_->all();
    const int h = world_.height();
    for (std::size_t i = 0; i < all.size(); ++i) {
        const Figure& f = all[i];
        if (f.used && (f.state == FigureState::GoingOut || f.state == FigureState::Working || f.state == FigureState::Returning || f.state == FigureState::CarryingOut)) workersOut_.insert(f.building);
        if (!f.used || hidden(f.pos.x, f.pos.y)) continue;
        // At its building's node it is inside: not drawn. On the step in from
        // the flag (north-west) the door stands open in its middle (the game's
        // walking code, steps 15..239 of 256); a step out shuts it.
        if (auto d = atDoor(f)) {
            if (f.distance == 0) continue;
            const bool goingIn = *d == f.pos;
            if (goingIn && f.distance > 14 && f.distance < 240) doorsOpen_.insert(d->y * world_.width() + d->x);
        }
        int row = f.pos.y;
        if (f.job == FigureJob::Builder && f.state == FigureState::Building) row = (f.pos.y + 1) % h;  // in front of the site
        else if (f.walkDir && f.distance > 0) {
            const NodePos from = world_.neighbour(f.pos, static_cast<Dir>((static_cast<int>(*f.walkDir) + 3) % kDirections));
            if ((f.pos.y + 1) % h == from.y) row = from.y;  // coming up from the row below
        }
        rowFigures_[row].push_back(static_cast<u16>(i));
    }
}

void MapView::drawFigure(const Figure& f) {
    // Position: between the previous node and `pos`, by the step's progress.
    SDL_FPoint to = nodePos(f.pos.x, f.pos.y);
    SDL_FPoint at = to;
    int dir = f.walkDir ? static_cast<int>(*f.walkDir) : static_cast<int>(Dir::SouthEast);
    int frame = 0;
    int walkingJob = -1;  // a work animation's walking frame: the job to draw
    if (f.walkDir && f.distance > 0) {
        NodePos from = world_.neighbour(f.pos, static_cast<Dir>((dir + 3) % kDirections));
        SDL_FPoint p0 = nodePos(from.x, from.y);
        // Between a flag and a building the step ends at the building's door
        // (the game's figure drawing), not at its node.
        if (auto d = atDoor(f); d && !(f.job == FigureJob::Builder && f.state == FigureState::Building)) {
            const SDL_FPoint door = doorOffset(*d);
            if (*d == f.pos) to.x += door.x, to.y += door.y;
            else p0.x += door.x, p0.y += door.y;
        }
        float t = static_cast<float>(f.distance) / 256.0f;
        float dx = p0.x - to.x, dy = p0.y - to.y;
        // nodePos of a wrapped neighbour may jump across the map.
        if (std::abs(dx) > geom::kTriangleWidth * 2 || std::abs(dy) > geom::kTriangleHeight * 8) dx = dy = 0;
        at = {to.x + dx * t, to.y + dy * t};
        frame = ((256 - f.distance) * 8 / 256) & 7;
        // A boat carrier's stroke (the game's sound at its frame 1).
        if (frame == 1 && f.road != kNone && network_)
            if (const Road* r = network_->road(f.road); r && r->type == RoadType::Sea) ++visible_.boats;
    }
    at = nearCamera(at);
    // A builder at work: at his place in front of the site, walking to his
    // next spot or playing the site's work animation there.
    if (f.job == FigureJob::Builder && f.state == FigureState::Building) {
        at.x += f.offX, at.y += f.offY;
        dir = f.face % kDirections;
        frame = (std::abs(f.offX) + std::abs(f.offY)) & 7;
        const Building* site = buildings_ && f.building < buildings_->size() ? &(*buildings_)[f.building] : nullptr;
        if (site && site->animating && workAnims_ && workPictures_ && site->animIndex < workAnims_->records.size()) {
            const AnimRecord& r = workAnims_->records[site->animIndex];
            if (r.command == AnimRecord::Frame && r.value != 0xFFFF && !r.walking) {
                const Sprite* sp = workPictures_->get(r.value, kPlayerColorBase + 4 * (f.player % 7));
                if (sp && sp->texture) {
                    SDL_FRect dst{(at.x + r.dx - static_cast<float>(sp->nx) - camX_) * zoom_, (at.y + r.dy - static_cast<float>(sp->ny) - camY_) * zoom_,
                                  static_cast<float>(sp->width) * zoom_, static_cast<float>(sp->height) * zoom_};
                    SDL_RenderTexture(renderer_, sp->texture, nullptr, &dst);
                }
                return;
            }
        }
    }
    if (f.job == FigureJob::Animal) {
        // Animals: map archive sprites 1600 + species values.
        if (!sprites_) return;
        const AnimalSpecies& sp = animalSpecies(f.species);
        visible_.ducks += f.species == 6;
        visible_.sheep += f.species == 8;
        int frames = std::max(1, sp.frames);
        int af = f.walkDir && f.distance > 0 ? ((256 - f.distance) * frames / 256) % frames : 0;
        int body = (f.task & kAnimalDead) ? sp.dead : sp.base + frames * dir + af;
        auto blitAt = [&](const Sprite* s) {
            if (!s || !s->texture) return;
            SDL_FRect dst{(at.x - static_cast<float>(s->nx) - camX_) * zoom_, (at.y - static_cast<float>(s->ny) - camY_) * zoom_,
                          static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
            SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
        };
        const Sprite* shadow = sprites_->get(kAnimalSpriteBase + sp.shadowBase + sp.shadowPerDir[static_cast<std::size_t>(dir)]);
        if (shadow && shadow->shadow && !(f.task & kAnimalDead)) blitAt(shadow);
        blitAt(sprites_->get(kAnimalSpriteBase + body));
        return;
    }
    if (f.job == FigureJob::Donkey) {
        // Donkeys: map archive 2000 + 8 * dir + frame, shadows 2048..2050,
        // a carried ware at map sprite 2350 + its graphic.
        if (!sprites_) return;
        static constexpr u16 kShadow[6] = {2048, 2049, 2050, 2048, 2049, 2050};
        static constexpr s8 kWareX[48] = {-1, -2, -3, -2, -1, 0,  1,  0,  -3, -2, -1, -1, -2, -3, -4, -3,
                                          -3, -3, -3, -2, -1, -1, -1, -2, 0,  0,  0,  1,  2,  2,  2,  1,
                                          3,  2,  2,  2,  3,  4,  4,  4,  2,  1,  0,  1,  2,  3,  4,  3};
        static constexpr s8 kWareY[48] = {-8,  -7,  -7,  -8,  -8,  -7,  -7,  -8,  -8,  -7,  -7,  -8,  -8,  -7,  -7,  -8,
                                          -10, -10, -10, -11, -11, -11, -10, -10, -13, -12, -12, -13, -13, -12, -12, -13,
                                          -13, -12, -12, -13, -13, -12, -12, -12, -10, -9,  -8,  -9,  -10, -9,  -9,  -10};
        auto blitAt = [&](const Sprite* s, float dx, float dy) {
            if (!s || !s->texture) return;
            SDL_FRect dst{(at.x + dx - static_cast<float>(s->nx) - camX_) * zoom_, (at.y + dy - static_cast<float>(s->ny) - camY_) * zoom_,
                          static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
            SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
        };
        const Sprite* shadow = sprites_->get(kShadow[dir]);
        if (shadow && shadow->shadow) blitAt(shadow, 0, 0);
        blitAt(sprites_->get(2000 + 8 * dir + frame), 0, 0);
        if (f.ware != kNone && wares_ && f.ware < wares_->size()) {
            int k = 8 * dir + frame;
            blitAt(sprites_->get(2350 + wareGraphic((*wares_)[f.ware].type)), kWareX[k], kWareY[k]);
        }
        return;
    }
    if (f.animating && workAnims_ && f.animIndex < workAnims_->records.size()) {
        // A work animation frame: a picture of its own, or the walking figure.
        const AnimRecord& r = workAnims_->records[f.animIndex];
        if (r.command == AnimRecord::Frame) {
            if (r.value == 0xFFFF) return;  // not shown (inside, or hidden)
            at.x += r.dx, at.y += r.dy;
            if (r.walking) {
                // The walking figure of job (low byte) facing (high byte).
                dir = (r.value >> 8) % kDirections;
                frame = animFrame_ & 7;
                walkingJob = r.value & 0xFF;
            } else if (workPictures_) {
                const Sprite* s = workPictures_->get(r.value, kPlayerColorBase + 4 * (f.player % 7));
                if (s && s->texture) {
                    SDL_FRect dst{(at.x - static_cast<float>(s->nx) - camX_) * zoom_, (at.y - static_cast<float>(s->ny) - camY_) * zoom_,
                                  static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
                    SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
                }
                return;
            }
        }
    }
    // Which figure set and block: a carrier with a ware uses CARRIER.BOB
    // with the ware's graphic, everybody else their job's JOBS.BOB block.
    const BobSet* bob = jobsBob_;
    int setId = 0;
    int nation = playerNation_[static_cast<std::size_t>(f.player % 7)] & 3;
    JobFigure jf = jobFigure(nation, walkingJob >= 0 ? walkingJob : static_cast<int>(f.job));
    if (f.ware != kNone && wares_ && f.ware < wares_->size() && carrierBob_) {
        bob = carrierBob_;
        setId = 1;
        jf = {wareGraphic((*wares_)[f.ware].type), 0};
    } else if (f.carryItem != 0xFF && carrierBob_) {
        // A worker bringing its product home, drawn carrying the ware.
        bob = carrierBob_;
        setId = 1;
        jf = {f.carryItem, 0};
    }
    // Body + overlay as the original composes them: body index
    // frame + 8 * dir + 48 * variant; link dir + 6 * variant + 12 * frame +
    // 96 * item gives the overlay (from blob `dir`) and a y offset.
    int bodyIndex = frame + 8 * dir + 48 * jf.variant;
    int linkIndex = dir + 6 * jf.variant + 12 * frame + 96 * jf.item;
    auto draw = [&](const Bitmap* bm, std::uint64_t key, float yOffset) {
        if (!bm) return;
        key |= static_cast<std::uint64_t>(setId) << 40 | static_cast<std::uint64_t>(f.player) << 32;
        auto it = bobCache_.find(key);
        if (it == bobCache_.end()) {
            Sprite sp;
            sp.texture = createRgbaTexture(renderer_, bm->width, bm->height, bitmapToRgba(*bm, spritePalette_, kPlayerColorBase + 4 * f.player));
            sp.width = bm->width, sp.height = bm->height, sp.nx = bm->nx, sp.ny = bm->ny;
            it = bobCache_.emplace(key, sp).first;
        }
        const Sprite& sp = it->second;
        if (!sp.texture) return;
        SDL_FRect dst{(at.x - static_cast<float>(sp.nx) - camX_) * zoom_, (at.y + yOffset - static_cast<float>(sp.ny) - camY_) * zoom_,
                      static_cast<float>(sp.width) * zoom_, static_cast<float>(sp.height) * zoom_};
        SDL_RenderTexture(renderer_, sp.texture, nullptr, &dst);
    };
    if (bodyIndex < static_cast<int>(bob->bodies.size()))
        draw(&bob->bodies[static_cast<std::size_t>(bodyIndex)], static_cast<std::uint64_t>(bodyIndex), 0);
    if (linkIndex < static_cast<int>(bob->links.size())) {
        const BobSet::Link& l = bob->links[static_cast<std::size_t>(linkIndex)];
        if (l.overlay < bob->overlays.size() && bob->overlayUsed[l.overlay])
            draw(&bob->overlays[l.overlay], (1ULL << 24) | l.overlay, static_cast<float>(static_cast<s16>(l.flag)));
    }

}

void MapView::drawBuilding(u16 id, SDL_FPoint p) {
    if (!buildings_ || id >= buildings_->size()) return;
    const Building& b = (*buildings_)[id];
    if (!b.used) return;
    int nation = playerNation_[static_cast<std::size_t>(b.player % 7)] & 3;
    SpriteCache* cache = nationCaches_[static_cast<std::size_t>(nation)].get();
    if (!cache) return;
    auto blit = [&](const Sprite* s) {
        if (!s) return;
        SDL_FRect dst{(p.x - static_cast<float>(s->nx) - camX_) * zoom_, (p.y - static_cast<float>(s->ny) - camY_) * zoom_,
                      static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
        SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
    };
    auto withShadow = [&](int sprite) {
        const Sprite* shadow = cache->get(sprite + 1);
        if (shadow && shadow->shadow) blit(shadow);
        blit(cache->get(sprite, kPlayerColorBase + 4 * (b.player % 7)));
    };
    if (!b.finished) {
        // Construction site, as the game draws it: its sign (nation sprite 455
        // and shadow), then the work done: the materials built in but the last,
        // each 100, plus the last one's counter (of 8) or, while waiting for
        // material, all of it; over the materials needed (100 each), at most
        // 100 %. Up to half the skeleton (+2) rises from the ground with its
        // shadow, then over the whole skeleton the building with its shadow.
        const BuildingTypeInfo& info = buildingType(b.type);
        const int total = 100 * (info.material(0) + info.material(1));
        int built = b.builtIn[0] + b.builtIn[1];
        const bool any = built > 0;
        if (built) --built;
        int done = 100 * built;
        if (b.counter == 0xFF) done += any ? 100 : 0;
        else done += 100 * b.counter / 8;
        const int percent = total > 0 ? std::min(100, 100 * done / total) : 0;
        withShadow(455);
        auto rising = [&](const Sprite* s, int part) {
            if (!s || part <= 0) return;
            const float h = static_cast<float>(part * s->height / 100);
            if (h <= 0) return;
            SDL_FRect src{0, static_cast<float>(s->height) - h, static_cast<float>(s->width), h};
            SDL_FRect dst{(p.x - static_cast<float>(s->nx) - camX_) * zoom_,
                          (p.y - static_cast<float>(s->ny) + src.y - camY_) * zoom_, static_cast<float>(s->width) * zoom_, h * zoom_};
            SDL_RenderTexture(renderer_, s->texture, &src, &dst);
        };
        const int base = 250 + 5 * info.gfx();
        const int colour = kPlayerColorBase + 4 * (b.player % 7);
        auto shadowOf = [&](int sprite) {
            const Sprite* sh = cache->get(sprite + 1);
            return sh && sh->shadow ? sh : nullptr;
        };
        if (percent >= 50) {
            withShadow(base + 2);
            const int part = 2 * (percent - 50);
            rising(shadowOf(base), part);
            rising(cache->get(base, colour), part);
        } else {
            rising(shadowOf(base + 2), 2 * percent);
            rising(cache->get(base + 2, colour), 2 * percent);
        }
        return;
    }
    // Finished building: sprite 250 + 5 * gfx and its shadow (+1) from the
    // owner's nation archive; its door open (+4) while someone goes in, and
    // while it waits for its worker, as the game shows it.
    // A mission's own headquarters picture (the game draws the shadow, the
    // building and, while open, the door from the mission's sprite set).
    if (b.type == kBuildingHeadquarters && missionHqSet_ >= 0 && missionHqSet_ < 6 && missionSprites_[static_cast<std::size_t>(missionHqSet_)]) {
        SpriteCache* m = missionSprites_[static_cast<std::size_t>(missionHqSet_)].get();
        blit(m->get(missionHq_[1]));
        blit(m->get(missionHq_[0], kPlayerColorBase + 4 * (b.player % 7)));
        if (missionHq_[2] > 0 && doorsOpen_.count(b.pos[1] * world_.width() + b.pos[0])) blit(m->get(missionHq_[2]));
        return;
    }
    const int picture = 250 + 5 * buildingType(b.type).gfx();
    withShadow(picture);
    // The mill's sails over it, with their shadow: 460 standing, 460 + 5 * frame
    // (0..7, turning) while it works (the game's "working" flag only: they go on
    // turning while the miller takes a sack out).
    if (b.type == 10) {
        int sails = 460;
        if (b.waiting) {
            const int f = (animFrame_ + id) & 7;
            sails += 5 * f;
            if (f == 6) ++visible_.mills;
        }
        withShadow(sails);
    }
    // (A new building opens its door and keeps it open until its first
    // settler is in: a workshop its worker, a military building a soldier;
    // storehouses and buildings without a worker shut it at once.)
    const BuildingTypeInfo& ti = buildingType(b.type);
    const bool waitingForWorker = (ti.category() == 1 && ti.workerJob() != 0xFF && !b.workerHome && !workersOut_.count(id)) ||
                                  (ti.military() && !b.occupied);
    if (waitingForWorker || doorsOpen_.count(b.pos[1] * world_.width() + b.pos[0]))
        blit(cache->get(254 + 5 * buildingType(b.type).gfx(), kPlayerColorBase + 4 * (b.player % 7)));
    // Chimney smoke while the building works (map 700 + 8 * style + frame,
    // translucent; the style varies by building) and a flag on some buildings
    // (map 740 + frame, player colour), at the nation's positions for the type.
    {
        static constexpr std::int16_t kExtras[4][32][6] = {  // has smoke, x, y, has flag, x, y
    {{0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {1, -15, -25, 0, 0, 0}, {1, -16, -33, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {1, -36, -32, 0, 0, 0}, {1, 20, -49, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {1, -26, -44, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 1, 8, -115}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}},
    {{1, 2, -34, 0, 0, 0}, {1, -5, -26, 0, 0, 0}, {1, 0, -32, 0, 0, 0}, {1, 4, -34, 0, 0, 0}, {1, -5, -36, 0, 0, 0}, {1, -10, -42, 0, 0, 0}, {1, -17, -45, 0, 0, 0}, {1, -30, -34, 0, 0, 0}, {1, -27, -38, 0, 0, 0}, {1, 8, -40, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {1, -21, -25, 0, 0, 0}, {1, -2, -36, 0, 0, 0}, {1, -9, -33, 0, 0, 0}, {1, -24, -35, 0, 0, 0}, {1, 16, -35, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {1, 4, -38, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {1, -12, -49, 0, 0, 0}, {0, 0, 0, 1, 5, -81}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}},
    {{0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {1, -30, -38, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {1, -23, -42, 0, 0, 0}, {1, 18, -56, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}},
    {{0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {1, 3, -33, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {1, 27, -40, 0, 0, 0}, {1, -20, -37, 0, 0, 0}, {1, -27, -47, 0, 0, 0}, {1, -32, -23, 0, 0, 0}, {1, 17, -52, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 1, 32, -6}, {0, 0, 0, 1, 30, -7}, {0, 0, 0, 1, 34, -6}, {0, 0, 0, 1, 31, -20}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 1, 36, -51}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}},
        };
        const std::int16_t* e = kExtras[nation][b.type % 32];
        auto at = [&](const Sprite* s, float x, float y) {
            if (!s || !s->texture) return;
            SDL_FRect dst{(x - static_cast<float>(s->nx) - camX_) * zoom_, (y - static_cast<float>(s->ny) - camY_) * zoom_,
                          static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
            SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
        };
        if (sprites_ && e[0] && b.workerHome && b.waiting)
            at(sprites_->get(700 + 8 * (id & 3) + ((animFrame_ + id) & 7)), p.x + e[1], p.y + e[2]);
        if (sprites_ && e[3]) at(sprites_->get(740 + ((animFrame_ + id) & 7), kPlayerColorBase + 4 * (b.player % 7)), p.x + e[4], p.y + e[5]);
        // A harbour's animated part (pictures gfx 50..57 of the nation).
        if (b.type == 23) blit(cache->get(250 + 5 * (50 + ((animFrame_ + id) & 7)), kPlayerColorBase + 4 * (b.player % 7)));
        // A donkey breeder's donkeys: one for every 26 points of productivity
        // (at most 3), at the nation's places (map 2180 + the frame sequence).
        if (sprites_ && b.type == 8) {
            static constexpr std::int8_t kDonkeyAt[4][3][2] = {{{3, -20}, {16, -21}, {29, -21}},
                                                               {{7, -17}, {18, -17}, {28, -17}},
                                                               {{5, -17}, {17, -18}, {30, -18}},
                                                               {{13, -8}, {26, -9}, {39, -9}}};
            static constexpr u8 kDonkeyFrame[40] = {2, 1, 2, 3, 4, 5, 6, 7, 7, 7, 7, 7, 6, 6, 6, 7, 7, 7, 6, 5,
                                                    5, 4, 3, 2, 1, 1, 2, 3, 4, 5, 6, 7, 7, 7, 6, 7, 6, 5, 4, 3};
            const int n = std::min(b.productivity / 26, 3);
            for (int i = 0; i < n; ++i)
                at(sprites_->get(2180 + kDonkeyFrame[static_cast<std::size_t>((animFrame_ + 7 * i) % 40)]), p.x + kDonkeyAt[nation][i][0],
                   p.y + kDonkeyAt[nation][i][1]);
        }
        // An occupied military building's pennant for its zone (inland,
        // centre, border: map 3150 + 4 * zone + frame, player colour).
        if (sprites_ && b.type >= 25 && b.type <= 28 && b.occupied) {
            static constexpr std::int8_t kPennantAt[4][4][2] = {{{28, -17}, {29, -17}, {-26, -10}, {-2, -71}},
                                                                {{21, -18}, {21, -18}, {15, -51}, {-37, -31}},
                                                                {{17, -43}, {-3, -47}, {36, -50}, {22, -51}},
                                                                {{-8, -37}, {7, -46}, {-20, -25}, {-46, -61}}};
            const auto* pos = kPennantAt[nation][b.type - 25];
            at(sprites_->get(3150 + 4 * std::clamp(b.zone, 0, 2) + (animFrame_ & 3), kPlayerColorBase + 4 * (b.player % 7)), p.x + pos[0], p.y + pos[1]);
        }
        // Production stopped: the sign (map 46) at the nation's place for it
        // (the building records' bytes 30, 31).
        if (sprites_ && b.stopped) {
            const std::size_t rec = static_cast<std::size_t>((nation * 32 + b.type % 32) * 36);
            const auto spot8 = [&](std::size_t k) { return static_cast<float>(static_cast<std::int8_t>(exeTableU8(ExeTable::BuildingSpots, rec + k))); };
            at(sprites_->get(46), p.x + spot8(30), p.y + spot8(31));
        }
        // A pig farm's pigs: one more for every 15 points of productivity (at
        // most 5), each with its shadow, at the nation's places (map 2100+).
        if (sprites_ && b.type == 7) {
            static constexpr std::int8_t kPigAt[4][5][2] = {{{-17, 0}, {-25, 11}, {-8, 8}, {-18, 21}, {2, 20}},
                                                            {{8, -5}, {25, -13}, {-11, 7}, {-31, 12}, {-13, 16}},
                                                            {{-16, -1}, {-36, -2}, {-34, 7}, {-16, 11}, {-22, 21}},
                                                            {{2, -9}, {-17, 3}, {16, 2}, {-26, 14}, {-6, 13}}};
            const int n = b.productivity / 15;
            const int frame = static_cast<int>(animFrame_);
            for (int i = 0; i < 5 && i <= n; ++i) {
                const float x = p.x + kPigAt[nation][i][0], y = p.y + kPigAt[nation][i][1];
                at(sprites_->get(i ? 2161 : 2160), x, y);
                at(sprites_->get(i ? 2112 + (12 * i + frame) % 48 : 2100 + frame % 12), x, y);
                ++visible_.pigs;
            }
        }
    }
    // A workshop at work: its animation frame (ROM_BOBS picture) over the building.
    if (b.animating && b.finished && workAnims_ && workPictures_ && b.animIndex < workAnims_->records.size()) {  // (a site's: the builder's)
        const AnimRecord& r = workAnims_->records[b.animIndex];
        if (r.command == AnimRecord::Frame && r.value != 0xFFFF && !r.walking) {
            const Sprite* s = workPictures_->get(r.value, kPlayerColorBase + 4 * (b.player % 7));
            if (s && s->texture) {
                float fx = p.x + r.dx, fy = p.y + r.dy;
                SDL_FRect dst{(fx - static_cast<float>(s->nx) - camX_) * zoom_, (fy - static_cast<float>(s->ny) - camY_) * zoom_,
                              static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
                SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
            }
        }
    }
    // Soldier flags (map sprites 3162 + frame, player colour): one per soldier
    // inside, at most four; the headquarters always shows four. They hang
    // 3 pixels apart at the building's flag position for its nation.
    int flags = 0;
    if (b.type == kBuildingHeadquarters) flags = 4;
    else if (buildingType(b.type).military())
        for (int n : b.soldiers) flags += n;
    flags = std::min(flags, 4);
    if (flags > 0 && sprites_) {
        static constexpr std::int16_t kFlagPos[4][32][2] = {
    {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {-18, -112}, {-24, -33}, {9, -59}, {-2, -76}, {23, -71}, {0, 0}, {0, 0}, {0, 0}},
    {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {20, -52}, {-5, -48}, {-5, -48}, {-9, -72}, {-12, -56}, {0, 0}, {0, 0}, {0, 0}},
    {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {-19, -90}, {-9, -47}, {15, -56}, {17, -60}, {0, -41}, {0, 0}, {0, 0}, {0, 0}},
    {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {-12, -100}, {24, -33}, {19, -37}, {31, -89}, {35, -66}, {0, 0}, {0, 0}, {0, 0}},
        };
        const std::int16_t* off = kFlagPos[nation][b.type % 32];
        for (int i = 0; i < flags; ++i) {
            int frame = (animFrame_ + id + 3 * i) & 7;
            const Sprite* s = sprites_->get(3162 + frame, kPlayerColorBase + 4 * (b.player % 7));
            if (!s || !s->texture) continue;
            float fx = p.x + off[0], fy = p.y + off[1] - 2 + 3.0f * static_cast<float>(i);
            SDL_FRect dst{(fx - static_cast<float>(s->nx) - camX_) * zoom_, (fy - static_cast<float>(s->ny) - camY_) * zoom_,
                          static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
            SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
        }
    }
}

std::optional<NodePos> MapView::nodeAtScreen(float sx, float sy, int screenW, int screenH) const {
    (void)screenW, (void)screenH;
    float wx = camX_ + sx / zoom_, wy = camY_ + sy / zoom_;
    int cy = static_cast<int>(std::floor(wy / geom::kTriangleHeight));
    float best = 1e30f;
    std::optional<NodePos> out;
    // Altitude lifts nodes up to 127 * 5 px; search the rows that could cover the point.
    for (int y = cy - 2; y <= cy + kAltitudeMarginRows + 12; ++y) {
        int cx = static_cast<int>(std::floor(wx / geom::kTriangleWidth));
        for (int x = cx - 2; x <= cx + 2; ++x) {
            SDL_FPoint n = nodePos(x, y);
            float d = (n.x - wx) * (n.x - wx) + (n.y - wy) * (n.y - wy);
            if (d < best) best = d, out = NodePos{wrapX(x), wrapY(y)};
        }
    }
    if (best > 40.0f * 40.0f) return std::nullopt;
    return out;
}

void MapView::drawBorders(int x0, int y0, int x1, int y1) {
    // Border stones (sprite 0 of the owner's nation archive, in the owner's
    // colour), drawn like the game's terrain pass: for each border edge bit of
    // a node (0x10 to E, 0x20 to SE, 0x40 to SW, see territory.cpp) three
    // stones along the edge, at both ends and halfway, when the edge is seen.
    auto at = [&](int x, int y, int d) {
        // Neighbour of unwrapped (x, y) in direction d (E, SE, SW).
        const int l = (y & 1) ? x : x - 1;  // the column of the row below to the left
        switch (d) {
            case 0: return std::pair{x + 1, y};
            case 1: return std::pair{l + 1, y + 1};
            default: return std::pair{l, y + 1};
        }
    };
    auto stoneAt = [&](const Sprite* stone, SDL_FPoint p) {
        SDL_FRect dst{(p.x - static_cast<float>(stone->nx) - camX_) * zoom_, (p.y - static_cast<float>(stone->ny) - camY_) * zoom_,
                      static_cast<float>(stone->width) * zoom_, static_cast<float>(stone->height) * zoom_};
        SDL_RenderTexture(renderer_, stone->texture, nullptr, &dst);
    };
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const NodePos n{wrapX(x), wrapY(y)};
            const u8 edges = world_.influence(n) & 0x70;
            const u8 owner = world_.owner(n);
            if (!edges || owner >= 7 || hidden(x, y)) continue;
            SpriteCache* cache = nationCaches_[static_cast<std::size_t>(playerNation_[owner] & 3)].get();
            const Sprite* stone = cache ? cache->get(0, kPlayerColorBase + 4 * owner) : nullptr;
            if (!stone) continue;
            const SDL_FPoint a = nodePos(x, y);
            for (int d = 0; d < 3; ++d) {
                if (!(edges & (0x10 << d))) continue;
                auto [mx, my] = at(x, y, d);
                if (hidden(mx, my)) continue;
                const SDL_FPoint b = nodePos(mx, my);
                for (int k = 0; k <= 2; ++k) {
                    const float t = static_cast<float>(k) / 2;
                    stoneAt(stone, {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
                }
            }
        }
}

}  // namespace s2
