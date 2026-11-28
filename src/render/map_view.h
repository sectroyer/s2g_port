// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "assets/landscape.h"
#include "sim/building_types.h"
#include "formats/bob.h"
#include "formats/anim.h"
#include "sim/figures.h"
#include "sim/wares.h"
#include "sim/network.h"
#include "sim/ships.h"
#include "sim/game.h"
#include "render/sprite_cache.h"

#include <SDL3/SDL.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace s2 {

// Sprite archives of the four nations (MBOB/<NATION>_Z.LST, W<NATION>_Z in winter),
// in the game's order: Roman, Viking, Japanese, African.
struct NationSprites {
    std::array<const ItemArchive*, 4> archives{};
};

// Draws the world: textured, shaded terrain triangles, roads, flags and
// static objects. The map wraps around in both directions.
class MapView {
public:
    MapView(SDL_Renderer* renderer, const World& world, const LandscapeAssets& assets,
            const RoadNetwork* network = nullptr, NationSprites nations = {});
    // Nation of each player (index into NationSprites).
    void setPlayerNations(const std::array<int, 7>& n) { playerNation_ = n; }
    void setBuildings(const std::vector<Building>* b) { buildings_ = b; }
    // Ships and ship hulls (BOOT_Z.LST); harbour sites in the quality overlay.
    void setShips(const std::vector<Ship>* ships, const ItemArchive* sprites);
    void setHarbourSites(std::function<bool(NodePos)> f) { harbourSite_ = std::move(f); }
    // Catapult stones in the air, and the game step now (for where they are).
    void setShots(const std::vector<Game::Shot>* shots) { shots_ = shots; }
    // The mission decorations' sprites (MIS0BOBS.LST .. MIS5BOBS.LST; null for missing ones).
    void setMissionSprites(const std::array<const ItemArchive*, 6>& archives);
    void setStep(std::uint64_t step) { step_ = step; }
    // Figures to draw and the carrier figure set (CARRIER.BOB).
    // jobs: JOBS.BOB, carriers: CARRIER.BOB (settlers carrying a ware).
    void setFigures(const Figures* f, const BobSet* jobs, const BobSet* carriers, const std::vector<Ware>* wares);
    // A road being laid out (nodes from its start flag), drawn over the map;
    // nullptr for none.
    void setRoadPlan(const std::vector<NodePos>* nodes) { roadPlan_ = nodes; }
    // Building-quality icons (map sprites 50..54) on the nodes of `player`'s
    // land; -1 hides them.
    void setQualityOverlay(int player) { qualityPlayer_ = player; }
    // A mission's headquarters picture: pictures of mission sprite set `set`
    // (building, shadow, open door; 0 none), or set -1 for the nation's.
    void setMissionHeadquarters(int set, std::array<int, 3> pictures) { missionHqSet_ = set, missionHq_ = pictures; }
    // Fog of war for `player` (0 or 1): what it has not seen is black; -1 shows all.
    void setViewer(int player) { viewer_ = player; }
    // Work animations (ROM_ANIM.DAT) and their pictures (CBOB/ROM_BOBS.LST).
    void setWorkAnimations(const Animations* anims, const ItemArchive* pictures);

    // What was on screen in the last frame, for the ambient sounds.
    struct Visible {
        int trees = 0, ducks = 0, sheep = 0, water = 0, pigs = 0;  // water: triangles
        // Drawn at the frame the game sounds them: fires at frame 0, mill
        // sails at frame 6, boat carriers rowing at frame 1.
        int fires = 0, mills = 0, boats = 0, ships = 0;
    };
    const Visible& visible() const { return visible_; }
    // Node closest to a screen point (accounts for altitude), or nullopt.
    std::optional<NodePos> nodeAtScreen(float sx, float sy, int screenW, int screenH) const;
    ~MapView();
    MapView(const MapView&) = delete;
    MapView& operator=(const MapView&) = delete;

    // Camera: world position (original pixels) of the screen's top-left corner.
    void scrollBy(float screenDx, float screenDy);
    void centerOnNode(int x, int y);
    // Centers the screen (of the given size) on a fractional node position.
    void centerScreenOn(float nodeX, float nodeY, int screenW, int screenH);
    // The camera itself (to come back to a place).
    SDL_FPoint camera() const { return {camX_, camY_}; }
    void setCamera(SDL_FPoint c);
    // Where a node is on the screen (screen pixels), as drawn.
    SDL_FPoint screenOf(NodePos n) const;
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
    void drawRoads(int x0, int y0, int x1, int y1);
    void drawBorders(int x0, int y0, int x1, int y1);
    void drawFlag(u16 flagId, SDL_FPoint p, int animFrame);
    void drawBuilding(u16 id, SDL_FPoint p);
    void drawFigure(const Figure& f);
    std::optional<NodePos> atDoor(const Figure& f) const;
    SDL_FPoint doorOffset(NodePos building) const;
    void collectFigures();
    std::unordered_set<int> doorsOpen_;  // buildings (by node) with someone in the door
    std::unordered_set<u16> workersOut_; // buildings whose worker is out at work
    std::unordered_map<int, std::vector<u16>> rowFigures_;   // by the row they are drawn in
    void drawShips();
    void drawShots();
    const std::vector<Game::Shot>* shots_ = nullptr;
    std::vector<Game::Shot> lastShots_, landed_;  // to play the dust of those that landed
    std::array<std::unique_ptr<SpriteCache>, 6> missionSprites_;
    std::uint64_t step_ = 0;
    SDL_FPoint nearCamera(SDL_FPoint p) const;
    void drawHull(u16 object, SDL_FPoint p);
    const std::vector<Ship>* ships_ = nullptr;
    std::unique_ptr<SpriteCache> shipSprites_;
    std::function<bool(NodePos)> harbourSite_;
    void drawRoadPlan();
    void drawQuality(int x0, int y0, int x1, int y1);
    int qualityPlayer_ = -1;
    int viewer_ = -1;
    bool hidden(int x, int y) const { return viewer_ >= 0 && !world_.seen({wrapX(x), wrapY(y)}, viewer_); }
    int animFrame_ = 0;  // object animation counter of the current frame
    int missionHqSet_ = -1;
    std::array<int, 3> missionHq_{};
    Visible visible_;
    const Animations* workAnims_ = nullptr;
    std::unique_ptr<SpriteCache> workPictures_;
    const std::vector<NodePos>* roadPlan_ = nullptr;
    // The planned road's segments as road-layer bits (drawn like a real road).
    std::unordered_map<std::size_t, u8> planBits_;
    void collectPlanBits();
    int wrapX(int x) const;
    int wrapY(int y) const;

    SDL_Renderer* renderer_;
    const World& world_;
    const RoadNetwork* network_;
    const std::vector<Building>* buildings_ = nullptr;
    const Figures* figures_ = nullptr;
    const BobSet* jobsBob_ = nullptr;
    const BobSet* carrierBob_ = nullptr;
    const std::vector<Ware>* wares_ = nullptr;
    std::unordered_map<std::uint64_t, Sprite> bobCache_;  // figure textures by set, kind, index and player
    NationSprites nations_;
    std::array<std::unique_ptr<SpriteCache>, 4> nationCaches_;
    std::array<int, 7> playerNation_{};
    Palette spritePalette_;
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
