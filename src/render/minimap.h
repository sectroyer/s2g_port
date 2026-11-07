// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "assets/landscape.h"
#include "formats/map.h"
#include "sim/world.h"

#include <SDL3/SDL.h>

#include <array>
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

    // What the map shows (the map window's buttons): the players' land in
    // their colours, buildings and flags, roads; zoomed: half the map around
    // the view.
    struct Layers {
        bool territory = true, buildings = true, roads = true, zoom = false;
    };
    // The picture again from the world: fog of war (nodes `player` has not
    // seen are black) and the layers.
    void update(const World& world, int player, const Layers& layers);
    void applyFog(const World& world, int player) { update(world, player, layers_); }
    const Layers& layers() const { return layers_; }
    // Width over height of the whole map as drawn (rows are half as tall).
    float aspect() const { return static_cast<float>(mapW_ * 2) / static_cast<float>(mapH_); }

    // Node under a screen point inside the last drawn area.
    std::optional<SDL_FPoint> nodeAt(float sx, float sy) const;
    // Where the view's centre is in the last drawn area (screen pixels): the
    // game marks it with map picture 23 (four arrows pointing at it).
    SDL_FPoint viewMark() const { return mark_; }

private:
    SDL_FPoint mark_{};
    SDL_Renderer* renderer_;
    int mapW_, mapH_;
    SDL_Texture* tex_ = nullptr;
    Bytes base_;  // the picture without fog
    Layers layers_;
    std::array<Rgb, 7> playerColor_{};
    SDL_FRect src_{};  // the part of the map shown (in nodes)
    SDL_FRect lastDst_{};
};

}  // namespace s2
