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

SDL_Vertex MapView::vertex(int nx, int ny, float u, float v) const {
    SDL_FPoint p = nodePos(nx, ny);
    float shade = shadeBrightness(map_.at(MapFile::Shading, wrapX(nx), wrapY(ny))) / kColorScale;
    SDL_Vertex vx;
    vx.position = {(p.x - camX_) * zoom_, (p.y - camY_) * zoom_};
    vx.color = {shade, shade, shade, 1.0f};
    vx.tex_coord = {u / kAtlasSize, v / kAtlasSize};
    return vx;
}

namespace {

// Node coordinates of a triangle's corners (unwrapped).
struct Tri {
    int x[3], y[3];
};

}  // namespace

void MapView::drawTerrain(int x0, int y0, int x1, int y1) {
    verts_.clear();
    auto emit = [&](int nx, int ny, float u, float v) { verts_.push_back(vertex(nx, ny, u, v)); };
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            // Neighbours below: odd rows are shifted right by half a triangle.
            int blX = (y & 1) ? x : x - 1;
            int brX = blX + 1;
            int wx = wrapX(x), wy = wrapY(y);

            const TerrainInfo& rsu = terrainInfo(map_.at(MapFile::TerrainRsu, wx, wy));
            TexRect r = terrainTexRect(landscape_, rsu);
            auto tx = static_cast<float>(r.x), ty = static_cast<float>(r.y);
            auto tw = static_cast<float>(r.w), th = static_cast<float>(r.h);
            if (rsu.diamond) {
                emit(x, y, tx + tw / 2, ty);
                emit(blX, y + 1, tx, ty + th / 2);
                emit(brX, y + 1, tx + tw, ty + th / 2);
            } else {
                emit(x, y, tx + tw / 2, ty);
                emit(blX, y + 1, tx, ty + th);
                emit(brX, y + 1, tx + tw, ty + th);
            }

            const TerrainInfo& usd = terrainInfo(map_.at(MapFile::TerrainUsd, wx, wy));
            r = terrainTexRect(landscape_, usd);
            tx = static_cast<float>(r.x), ty = static_cast<float>(r.y);
            tw = static_cast<float>(r.w), th = static_cast<float>(r.h);
            if (usd.diamond) {
                emit(x, y, tx, ty + th / 2);
                emit(x + 1, y, tx + tw, ty + th / 2);
                emit(brX, y + 1, tx + tw / 2, ty + th);
            } else {
                emit(x, y, tx, ty);
                emit(x + 1, y, tx + tw, ty);
                emit(brX, y + 1, tx + tw / 2, ty + th);
            }
        }
    }
    SDL_SetRenderColorScale(renderer_, kColorScale);
    SDL_SetTextureBlendMode(terrainTex_, SDL_BLENDMODE_NONE);
    SDL_RenderGeometry(renderer_, terrainTex_, verts_.data(), static_cast<int>(verts_.size()), nullptr, 0);
    drawEdges(x0, y0, x1, y1);
    SDL_SetRenderColorScale(renderer_, 1.0f);
}

// Where two triangles with different edge styles meet, the one with the higher
// priority draws its edge strip into the other: a triangle from the shared edge
// to the centre of the lower-priority triangle, the strip's solid top on the edge.
void MapView::drawEdges(int x0, int y0, int x1, int y1) {
    verts_.clear();
    auto edgeOf = [&](MapFile::Layer l, int x, int y) { return terrainInfo(map_.at(l, wrapX(x), wrapY(y))).edge; };
    auto blend = [&](int ax, int ay, int bx, int by, int ox, int oy, TerrainEdge e) {
        // (a, b) = shared edge, o = opposite corner of the covered triangle.
        int sy = edgeStripY(e);
        if (sy < 0) return;
        SDL_Vertex va = vertex(ax, ay, kEdgeStripX, static_cast<float>(sy));
        SDL_Vertex vb = vertex(bx, by, kEdgeStripX + kEdgeStripW, static_cast<float>(sy));
        SDL_Vertex vo = vertex(ox, oy, 0, 0);
        SDL_Vertex vc;
        vc.position = {(va.position.x + vb.position.x + vo.position.x) / 3, (va.position.y + vb.position.y + vo.position.y) / 3};
        float c = (va.color.r + vb.color.r + vo.color.r) / 3;
        vc.color = {c, c, c, 1.0f};
        vc.tex_coord = {(kEdgeStripX + kEdgeStripW / 2.0f) / kAtlasSize, static_cast<float>(sy + kEdgeStripH) / kAtlasSize};
        verts_.push_back(va);
        verts_.push_back(vb);
        verts_.push_back(vc);
    };
    auto pair = [&](TerrainEdge ea, TerrainEdge eb, const Tri& edgeAndA, int obx, int oby) {
        // edgeAndA: x/y[0..1] = shared edge, x/y[2] = opposite corner in triangle A.
        if (ea == eb) return;
        if (ea > eb) blend(edgeAndA.x[0], edgeAndA.y[0], edgeAndA.x[1], edgeAndA.y[1], obx, oby, ea);
        else blend(edgeAndA.x[0], edgeAndA.y[0], edgeAndA.x[1], edgeAndA.y[1], edgeAndA.x[2], edgeAndA.y[2], eb);
    };
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            int blX = (y & 1) ? x : x - 1;
            int brX = blX + 1;
            TerrainEdge rsu = edgeOf(MapFile::TerrainRsu, x, y);
            TerrainEdge usd = edgeOf(MapFile::TerrainUsd, x, y);
            // RSU(x,y) | USD(x,y), shared edge node-BR.
            pair(rsu, usd, Tri{{x, brX, blX}, {y, y + 1, y + 1}}, x + 1, y);
            // USD(x,y) | RSU(x+1,y), shared edge R-BR.
            int brX2 = brX + 1;  // bottom-right of (x+1, y)
            pair(usd, edgeOf(MapFile::TerrainRsu, x + 1, y), Tri{{x + 1, brX, x}, {y, y + 1, y}}, brX2, y + 1);
            // RSU(x,y) | USD(BL), shared edge BL-BR.
            int blbrX = ((y + 1) & 1) ? blX + 1 : blX;  // bottom-right of BL
            pair(rsu, edgeOf(MapFile::TerrainUsd, blX, y + 1), Tri{{blX, brX, x}, {y + 1, y + 1, y}}, blbrX, y + 2);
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
            if (ms.sprite < 0) continue;
            SDL_FPoint p = nodePos(x, y);
            // Shadow slots are a convention, not a rule: some hold ordinary sprites.
            const Sprite* shadow = sprites_->get(ms.shadow);
            if (shadow && shadow->shadow) blit(shadow, p);
            blit(sprites_->get(ms.sprite), p);
        }
    }
}

}  // namespace s2
