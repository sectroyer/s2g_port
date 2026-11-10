// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "assets/landscape.h"
#include "core/fs.h"
#include "core/vfs.h"
#include "editor/edit_map.h"
#include "formats/text.h"
#include "render/map_view.h"
#include "render/minimap.h"
#include "render/ui.h"
#include "sim/world.h"

#include <SDL3/SDL.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace s2 {

// The map editor's screen, as the game's editor has it: the map, a toolbar
// along the bottom (height, terrain, trees, resources, landscape objects,
// animals, start positions; the building-quality display, the overview, a
// new world, the options) and its windows, any number of them open at once,
// each where it was left. Drawn with the editor's own graphics (EDITRES,
// EDITIO, EDITBOB) in the landscape's palette; its texts are the editor's
// (DATA/TXT3/ONGAME). See docs/rules/editor.md.
class EditorScreen {
public:
    // `worlds`: where maps are saved (and listed with the game's WORLDS).
    EditorScreen(SDL_Renderer* renderer, Ui& ui, const Vfs& vfs, fs::path worlds, float mapZoom);
    ~EditorScreen();
    EditorScreen(const EditorScreen&) = delete;
    EditorScreen& operator=(const EditorScreen&) = delete;

    // A new world as the editor starts with (96 x 96 water).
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
    // Opens windows by name (for screenshots), comma separated: terrain,
    // trees, resources, objects, animals, positions, new, options, load,
    // save, test, overview, leave, picture; save-picture saves one.
    void showWindow(const std::string& names);

private:
    enum class Window { Terrain, Trees, Resources, Objects, Animals, Positions, NewWorld, Options, Load, Save, Test, Overview, Leave, Picture };
    static constexpr int kWindows = 14;
    struct Layout;  // a window's frame and elements
    Layout layout(Window w, float sw, float sh) const;
    bool isOpen(Window w) const;
    void openWindow(Window w);  // or brings it to the top
    void closeWindow(Window w);
    bool clickWindow(Window w, const Layout& l, float ux, float uy);

    std::string text(int id) const;
    void setMap(EditMap map);
    void refresh();  // the view's world from the map being edited
    void setMode(EditMap::Mode m);
    int choiceCount(EditMap::Mode m) const;
    std::string choiceName(EditMap::Mode m, int i) const;
    bool click(float ux, float uy, int button);
    void listWorlds(bool ownOnly);
    std::optional<NodePos> nodeUnderPointer() const;
    bool savePicture();
    void makeUi();
    std::string& field(int which);

    SDL_Renderer* renderer_;
    Ui& gameUi_;  // only for its scale
    const Vfs& vfs_;
    fs::path worlds_;
    float mapZoom_;
    TextArchive texts_;
    UiAssets assets_;
    std::unique_ptr<Ui> ui_;
    SDL_Cursor* cursor_ = nullptr;
    ItemArchive bobs_;
    std::optional<Palette> bobsPalette_;

    std::unique_ptr<EditMap> map_;
    int loadedLandscape_ = -1;
    LandscapeAssets landscape_;
    std::array<ItemArchive, kNations> nations_;
    World world_{1, 1, 0};
    std::unique_ptr<MapView> view_;
    std::unique_ptr<Minimap> minimap_;
    bool leaving_ = false;

    EditMap::Brush brush_;
    std::array<int, 8> choices_{};  // per mode
    bool showQuality_ = false;
    bool painting_ = false, scrolling_ = false;
    std::vector<Window> open_;                // the open windows, the top one last
    std::array<Movable, kWindows> moves_{};  // where each was moved
    std::string name_;     // the world's file name (load and save windows)
    int editing_ = -1;     // the text field typed into: 0 title, 1 author, 2 picture name, 3 file name
    std::vector<fs::path> worldFiles_;
    int listFirst_ = 0, listChosen_ = -1;
    int newW_ = 96, newH_ = 96, newLandscape_ = 0, newTerrain_ = 14;
    std::vector<EditMap::TestLine> testLines_;
    std::string pictureName_ = "mapa";
    int pictureScale_ = 4;
    std::string notice_;
    Uint64 noticeUntil_ = 0;
    int screenW_ = 0, screenH_ = 0;
};

}  // namespace s2
