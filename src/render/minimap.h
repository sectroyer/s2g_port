#pragma once

#include "assets/landscape.h"
#include "formats/map.h"
#include "sim/world.h"

#include <SDL3/SDL.h>

#include <optional>

namespace s2 {

// Overview map: one pixel per node, coloured by terrain and shading, trees darker.
class Minimap {
public:
    Minimap(SDL_Renderer* renderer, const MapFile& map, const LandscapeAssets& assets);
    ~Minimap();
    Minimap(const Minimap&) = delete;
    Minimap& operator=(const Minimap&) = delete;

    // Draws into `area` (keeps the map's aspect ratio) and outlines the view,
    // given as a rectangle in node units (may extend past the map edges).
    void draw(const SDL_FRect& area, const SDL_FRect& viewNodes);

    // Fog of war: nodes `player` has not seen are black.
    void applyFog(const World& world, int player);

    // Node under a screen point inside the last drawn area.
    std::optional<SDL_FPoint> nodeAt(float sx, float sy) const;

private:
    SDL_Renderer* renderer_;
    int mapW_, mapH_;
    SDL_Texture* tex_ = nullptr;
    Bytes base_;  // the picture without fog
    SDL_FRect lastDst_{};
};

}  // namespace s2
