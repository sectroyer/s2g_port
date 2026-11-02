#pragma once

#include "assets/landscape.h"
#include "formats/map.h"
#include "render/sprite_cache.h"

#include <SDL3/SDL.h>

#include <memory>

namespace s2 {

// Draws a map: textured, shaded terrain triangles plus static objects.
// The map wraps around in both directions.
class MapView {
public:
    MapView(SDL_Renderer* renderer, const MapFile& map, const LandscapeAssets& assets);
    ~MapView();
    MapView(const MapView&) = delete;
    MapView& operator=(const MapView&) = delete;

    // Camera: world position (original pixels) of the screen's top-left corner.
    void scrollBy(float screenDx, float screenDy);
    void centerOnNode(int x, int y);
    // Centers the screen (of the given size) on a fractional node position.
    void centerScreenOn(float nodeX, float nodeY, int screenW, int screenH);
    // Visible area in node units (x = columns, y = rows).
    SDL_FRect viewInNodes(int screenW, int screenH) const;
    void zoomAt(float factor, float screenX, float screenY);
    float zoom() const { return zoom_; }
    void setZoom(float z);

    void draw(int screenW, int screenH, std::uint64_t timeMs);

    // World pixel position of a node, using unwrapped node coordinates.
    SDL_FPoint nodePos(int x, int y) const;

private:
    void drawTerrain(int x0, int y0, int x1, int y1);
    void drawEdges(int x0, int y0, int x1, int y1);
    SDL_Vertex vertex(int nx, int ny, float u, float v, bool unlit) const;
    void drawObjects(int x0, int y0, int x1, int y1, std::uint64_t timeMs);
    int wrapX(int x) const;
    int wrapY(int y) const;

    SDL_Renderer* renderer_;
    const MapFile& map_;
    void updateTerrainTexture(std::uint64_t timeMs);

    const IffImage& textures_;
    int landscape_ = 0;
    Palette basePalette_;
    std::vector<ColorRange> colorRanges_;
    Palette lastPalette_;
    bool terrainUploaded_ = false;
    SDL_Texture* terrainTex_ = nullptr;
    std::unique_ptr<SpriteCache> sprites_;
    float camX_ = 0, camY_ = 0;
    float zoom_ = 1;
    std::vector<SDL_Vertex> verts_;
    Bytes rgba_;
};

}  // namespace s2
