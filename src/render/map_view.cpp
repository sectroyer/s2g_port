#include "render/map_view.h"

#include "assets/rgba.h"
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

MapView::MapView(SDL_Renderer* renderer, const MapFile& map, const LandscapeAssets& assets)
    : renderer_(renderer), map_(map), textures_(assets.textures), landscape_(assets.landscape) {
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
    if (terrainTex_) SDL_DestroyTexture(terrainTex_);
}

int MapView::wrapX(int x) const { return ((x % map_.width) + map_.width) % map_.width; }
int MapView::wrapY(int y) const { return ((y % map_.height) + map_.height) % map_.height; }

SDL_FPoint MapView::nodePos(int x, int y) const {
    int alt = map_.at(MapFile::Altitude, wrapX(x), wrapY(y));
    float px = static_cast<float>(x * geom::kTriangleWidth + ((y & 1) ? geom::kTriangleWidth / 2 : 0));
    float py = static_cast<float>(y * geom::kTriangleHeight - alt * geom::kHeightFactor);
    return {px, py};
}

void MapView::scrollBy(float dx, float dy) {
    camX_ += dx / zoom_;
    camY_ += dy / zoom_;
    float worldW = static_cast<float>(map_.width * geom::kTriangleWidth);
    float worldH = static_cast<float>(map_.height * geom::kTriangleHeight);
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
    updateTerrainTexture(timeMs);
    drawTerrain(x0, y0, x1, y1);
    drawObjects(x0, y0, x1, y1, timeMs);
}

SDL_Vertex MapView::vertex(int nx, int ny, float u, float v, bool unlit) const {
    SDL_FPoint p = nodePos(nx, ny);
    float shade = (unlit ? 1.0f : shadeBrightness(map_.at(MapFile::Shading, wrapX(nx), wrapY(ny)))) / kColorScale;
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
            const TerrainInfo& up = terrainInfo(map_.at(MapFile::TerrainRsu, wx, wy));
            for (int i = 0; i < 3; ++i)
                verts_.push_back(vertex(t.up[i].x, t.up[i].y, up.up[i].u / kFixed, up.up[i].v / kFixed, up.unlit));
            const TerrainInfo& down = terrainInfo(map_.at(MapFile::TerrainUsd, wx, wy));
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
    auto terrainAt = [&](MapFile::Layer l, NodeRef n) { return map_.at(l, wrapX(n.x), wrapY(n.y)); };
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
            u8 up = terrainAt(MapFile::TerrainRsu, node);
            u8 down = terrainAt(MapFile::TerrainUsd, node);
            // Upward triangle: edges node-BR, BR-BL, BL-node.
            strip(up, down, t.up[0], t.up[1], t.up);
            strip(up, terrainAt(MapFile::TerrainUsd, t.up[2]), t.up[1], t.up[2], t.up);
            strip(up, terrainAt(MapFile::TerrainUsd, NodeRef{x - 1, y}), t.up[2], t.up[0], t.up);
            // Downward triangle: edges node-R, R-BR, BR-node.
            strip(down, terrainAt(MapFile::TerrainRsu, topRightOf(x, y)), t.down[0], t.down[1], t.down);
            strip(down, terrainAt(MapFile::TerrainRsu, NodeRef{x + 1, y}), t.down[1], t.down[2], t.down);
            strip(down, up, t.down[2], t.down[0], t.down);
        }
    }
    SDL_SetTextureBlendMode(terrainTex_, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(renderer_, terrainTex_, verts_.data(), static_cast<int>(verts_.size()), nullptr, 0);
}

void MapView::drawObjects(int x0, int y0, int x1, int y1, std::uint64_t timeMs) {
    int animFrame = static_cast<int>(timeMs / kTreeFrameMs);
    auto blit = [&](const Sprite* s, SDL_FPoint p) {
        if (!s) return;
        SDL_FRect dst{(p.x - static_cast<float>(s->nx) - camX_) * zoom_, (p.y - static_cast<float>(s->ny) - camY_) * zoom_,
                      static_cast<float>(s->width) * zoom_, static_cast<float>(s->height) * zoom_};
        SDL_RenderTexture(renderer_, s->texture, nullptr, &dst);
    };
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            int wx = wrapX(x), wy = wrapY(y);
            MapObject obj = decodeMapObject(map_.at(MapFile::ObjectIndex, wx, wy), map_.at(MapFile::ObjectType, wx, wy));
            if (obj.kind == MapObjectKind::None) continue;
            // Desynchronize trees a little so a forest doesn't sway in lockstep.
            MapObjectSprite ms = mapObjectSprite(obj, animFrame + wx * 3 + wy * 5);
            if (ms.sprite.archive != SpriteArchive::Map) continue;  // mission sprites not loaded yet
            SDL_FPoint p = nodePos(x, y);
            // Shadow slots are a convention, not a rule: check it really is a shadow.
            const Sprite* shadow = sprites_->get(ms.shadow.index);
            if (shadow && shadow->shadow) blit(shadow, p);
            blit(sprites_->get(ms.sprite.index), p);
        }
    }
}

}  // namespace s2
