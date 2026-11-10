// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "assets/landscape.h"
#include "core/fs.h"
#include "core/vfs.h"
#include "editor/edit_map.h"
#include "formats/text.h"
#include "render/map_view.h"
#include "render/ui.h"
#include "sim/world.h"

#include <SDL3/SDL.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace s2 {

// The map editor's screen, laid out as the game's editor: the map, a
// toolbar along the bottom (height, terrain, trees, resources, landscape
// objects, animals, start positions; the building-quality display, a new
// world, the world menu) and a window with the choices of the tool in use.
// Its texts are the editor's own (DATA/TXT3/ONGAME). See docs/rules/editor.md.
class EditorScreen {
public:
    // `worlds`: where maps are saved (and listed with the game's WORLDS).
    EditorScreen(SDL_Renderer* renderer, Ui& ui, const Vfs& vfs, fs::path worlds, float mapZoom);
    ~EditorScreen();
    EditorScreen(const EditorScreen&) = delete;
    EditorScreen& operator=(const EditorScreen&) = delete;

    // A new world as the editor starts with (96 x 96 greenland meadow).
    void start();
    bool load(const fs::path& file);
    bool save(const std::string& name);

    enum class Result { None, Leave };
    // `density`: window pixels per point (events come in points).
    Result event(const SDL_Event& ev, float density);
    // Once a frame: the tool is applied while the left button is held.
    void update();
    void draw(int screenW, int screenH);

    const EditMap& map() const { return *map_; }

private:
    enum class Window { None, Choices, Positions, NewWorld, WorldMenu, Load, Test };

    std::string text(int id) const;
    void setMap(EditMap map);
    void refresh();  // the view's world from the map being edited
    void setMode(EditMap::Mode m);
    void openWindow(Window w);
    int choiceCount() const;
    std::string choiceName(int i) const;
    bool click(float ux, float uy, int button);
    void listWorlds();
    std::optional<NodePos> nodeUnderPointer() const;

    SDL_Renderer* renderer_;
    Ui& ui_;
    const Vfs& vfs_;
    fs::path worlds_;
    float mapZoom_;
    TextArchive texts_;
    ItemArchive icons_;  // DATA/IO/EDITIO

    std::unique_ptr<EditMap> map_;
    int loadedLandscape_ = -1;
    LandscapeAssets landscape_;
    std::array<ItemArchive, kNations> nations_;
    World world_{1, 1, 0};
    std::vector<Building> hqs_;  // the start positions, drawn as headquarters
    std::unique_ptr<MapView> view_;

    EditMap::Brush brush_;
    std::array<int, 8> choices_{};  // per mode
    bool showQuality_ = false;
    bool painting_ = false, scrolling_ = false;
    Window window_ = Window::None;
    Movable windowMove_;
    std::string name_;  // the world's file name (world menu)
    bool editingName_ = false;
    std::vector<fs::path> worldFiles_;
    int listFirst_ = 0;
    // The new world window's fields.
    int newW_ = 96, newH_ = 96, newLandscape_ = 0, newTerrain_ = 9;
    std::vector<EditMap::TestLine> testLines_;
    std::string notice_;
    Uint64 noticeUntil_ = 0;
    int screenW_ = 0, screenH_ = 0;
};

}  // namespace s2
