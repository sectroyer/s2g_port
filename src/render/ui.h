// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/archive.h"
#include "formats/bob.h"

#include <SDL3/SDL.h>

#include <optional>

#include <array>
#include <vector>
#include <string>
#include <string_view>
#include <unordered_map>

namespace s2 {

class Vfs;

// A window the player can move by its title bar (like the game's): how far
// it is from where it would be.
struct Movable {
    float dx = 0, dy = 0;
    SDL_FRect moved(SDL_FRect r) const { return {r.x + dx, r.y + dy, r.w, r.h}; }
};

// The game's user-interface graphics: RESOURCE.DAT (fonts, window pieces,
// cursors), IO.DAT (backgrounds, frames, icons) and the nations' building
// icons (MBOB/<nation>_ICON.LST, indexed by the building's graphics id).
struct UiAssets {
    ItemArchive resource;
    ItemArchive io;
    std::array<ItemArchive, 4> icons;
    Palette palette;
};
UiAssets loadUiAssets(const Vfs& vfs);

// Draws windows, buttons, icons and text the way the game does, in screen
// pixels times a scale factor.
class Ui {
public:
    Ui(SDL_Renderer* renderer, const UiAssets& assets);
    ~Ui();
    Ui(const Ui&) = delete;
    Ui& operator=(const Ui&) = delete;

    void setScale(float s) { scale_ = s; }
    // A touch screen: tooltips larger, above the control instead of the finger.
    void setTouch(bool t) { touch_ = t; }
    // The game's mouse pointer (RESOURCE.DAT `handa`) as the system cursor,
    // scaled by `factor`; nullptr if it is missing.
    SDL_Cursor* createCursor(int factor) const;
    // A square picture `index` of `archive` (in `palette`), scaled up by
    // `factor`, for the window's and the Dock's icon; nullptr if missing.
    static SDL_Surface* createIcon(const ItemArchive& archive, int index, const Palette& palette, int factor);
    float scale() const { return scale_; }

    // Game font sizes (RESOURCE.DAT font09, font11, font14).
    enum class FontSize { Small, Normal, Large };
    // The windows' title font (the map editor's are small).
    void setTitleFont(FontSize f) { titleFont_ = f; }

    static constexpr float kTitleHeight = 20, kSideWidth = 10, kBottomHeight = 11;
    // A window frame with title bar (and its close button on the left);
    // `outer` in unscaled UI pixels. Returns the client area. The title bar
    // as the game draws it: lit while the window is dragged, plain for a
    // window that is not the active one (`active` false), else active.
    SDL_FRect window(SDL_FRect outer, std::string_view gameTitle, Movable* movable = nullptr, bool active = true);
    // The green striped background (IO back_05) some of the game's windows
    // have over the whole client area: the main selection, distribution,
    // tools, transport and game over.
    void stripes(SDL_FRect outer);
    // Moving windows: the title bars drawn this frame are handles; a press
    // on one (not on the close button) picks its window up, motion moves it.
    void beginFrame() { handles_.clear(), helpButtons_.clear(); }
    bool grab(float x, float y);
    bool dragging() const { return dragged_ != nullptr; }
    void dragTo(float x, float y);
    void release() { dragged_ = nullptr; }
    // The window picked up last, and where its close button is (in UI pixels).
    const Movable* grabbed() const { return dragged_; }
    SDL_FPoint grabbedClose() const { return grabbedClose_; }
    // Where the close button is, for a window at `outer`.
    static SDL_FRect closeButton(SDL_FRect outer) { return {outer.x + 10, outer.y + 2, 16, 16}; }

    // A raised button filled with background texture `back` (IO back_00..11,
    // in pairs: see button()); lit while the pointer is over it. A disabled
    // one is drawn grey and never lit.
    // `held`: being pressed right now (a finger or the mouse button down on it): pushed in and lit.
    void button(SDL_FRect r, int back, bool pressed = false, bool disabled = false, bool held = false);
    // The pointer in UI pixels, and whether it is over `r`.
    SDL_FPoint pointer() const;
    // A fixed pointer instead of the mouse's (for screenshots).
    void setPointer(std::optional<SDL_FPoint> p) { fixedPointer_ = p; }
    bool under(SDL_FRect r) const;
    // A picture centred in `r`, grey on a disabled button.
    void ioIcon(int index, SDL_FRect r, bool disabled = false);
    // An IO.DAT picture made smaller to fit `r` (the port's small buttons).
    void ioIconFit(int index, SDL_FRect r);
    void buildingIcon(int nation, int gfx, SDL_FRect r);
    // A picture of any archive centred in `r` (the editor's EDITIO icons).
    void archiveIcon(const ItemArchive& a, int index, SDL_FRect r);
    // A RESOURCE.DAT picture by name, top-left at (x, y); returns its size.
    SDL_FPoint resourcePicture(std::string_view name, float x, float y);
    // Pictures from the landscape's map archive (ware icons are 2250 + graphic).
    void setMapArchive(const ItemArchive* archive, const Palette* palette) { map_ = archive, mapPalette_ = palette; }
    void mapIcon(int index, SDL_FRect r);
    const Palette* mapPalette() const { return mapPalette_; }
    // Any picture of an archive (in `pal`, else the UI palette), top-left at (x, y); returns its size.
    SDL_FPoint picture(const ItemArchive& a, int index, float x, float y, const Palette* pal = nullptr);
    SDL_FPoint pictureSize(const ItemArchive& a, int index, const Palette* pal = nullptr);
    // A picture placed by its own origin at (x, y), as on the map, in player colour `color`.
    void sprite(const ItemArchive& a, int index, float x, float y, int color, const Palette* pal);
    // A picture of the map archive placed by its origin.
    void mapSprite(int index, float x, float y) {
        if (map_ && mapPalette_) sprite(*map_, index, x, y, 128, mapPalette_);
    }
    // A settler standing (JOBS.BOB, facing south-east, first frame) with its
    // feet at (x, y), as the ship register shows its passengers.
    void setJobFigures(const BobSet* jobs) { jobs_ = jobs; }
    void figure(int nation, int job, int player, float x, float y);
    // The nations' map archives (buildings), in the landscape's palette.
    void setNationArchives(const std::array<const ItemArchive*, 4>& a) { nations_ = a; }
    // A nation's picture placed by its origin, in `player`'s colour (-1: none, e.g. a shadow).
    void nationSprite(int nation, int index, float x, float y, int player);
    // An IO.DAT picture placed by its origin.
    void ioSprite(int index, float x, float y);
    // Darkens `r` like three shadows over it (the game's strips behind wares).
    void shade(SDL_FRect r);
    // The game's desktop around the map: its 12-pixel frame (RESOURCE.DAT
    // msk_6_1 / msk_8_1 / msk10_1 by the screen's size, its edges repeated
    // to fit) and the four corner statues (dskbobol, dskbobor, dskbobul,
    // dskbobur), for a screen of `w` x `h` UI pixels.
    void screenFrame(float w, float h);
    // A texture filling `r` (UI pixels).
    void texture(SDL_Texture* t, SDL_FRect r);
    // The size of an IO.DAT picture (0, 0 if there is none).
    SDL_FPoint ioSize(int index);
    void wareIcon(int wareType, SDL_FRect r);

    // Text in game encoding; `color` is the player-colour ramp used to tint it.
    void text(float x, float y, std::string_view gameText, FontSize size = FontSize::Normal, int color = kTextYellow);
    // Whether the font has a picture for a character (game text byte).
    bool hasGlyph(unsigned char c, FontSize size = FontSize::Normal) const;
    float textWidth(std::string_view gameText, FontSize size = FontSize::Normal) const;
    // A game text label centred in `r` as the game's are: in `size` (the
    // small font when the normal one does not fit), its top at
    // (h - font height) / 2 + 1.
    void label(SDL_FRect r, std::string_view gameText, FontSize size = FontSize::Normal, int color = kTextYellow);
    // Plain shapes in a palette colour (e.g. 128 + 4 * player + 1 for a player).
    void line(float x0, float y0, float x1, float y1, int paletteIndex);
    void fill(SDL_FRect r, int paletteIndex);
    static constexpr int kTextYellow = 1;  // palette 1..4: yellow to orange
    static constexpr int kTextRed = 136;   // red (the inventory's empty counts)

    // Tooltips (the game's texts for its buttons): a window names the
    // control at `r` while it draws; the one under the mouse is drawn by
    // drawTip() at the end of the frame, next to the pointer.
    void tip(SDL_FRect r, std::string_view gameText);
    // A window's help button (the game's question mark, IO.DAT 225) in its
    // bottom right corner, for the game's help text `help`; clicks on it are
    // found with helpAt() before the windows see them.
    void helpButton(SDL_FRect window, int help);
    // The same at `r` (a window that places it itself).
    void helpButtonAt(SDL_FRect r, int help);
    std::optional<int> helpAt(float x, float y) const;
    void drawTip();
    // The tooltip of this frame (before drawTip() shows and clears it).
    const std::string& currentTip() const { return tip_; }

private:
    std::string tip_;
    std::vector<std::pair<SDL_FRect, Movable*>> handles_;
    Movable* dragged_ = nullptr;
    float grabX_ = 0, grabY_ = 0;
    SDL_FPoint grabbedClose_{};
    float tipX_ = 0, tipY_ = 0;  // in screen pixels (a control may be drawn at its own scale)
    SDL_FRect tipRect_{};        // the control's, in screen pixels
    bool touch_ = false;
    FontSize titleFont_ = FontSize::Normal;
    struct Tex {
        SDL_Texture* texture = nullptr;
        int w = 0, h = 0, nx = 0, ny = 0;
    };
    const Tex* tex(const ItemArchive& a, std::size_t index, int color = 128, const Palette* pal = nullptr);
    const Tex* resource(std::string_view name);
    const Font* font(FontSize size) const;
    void blit(const Tex* t, float x, float y);
    void tile(const Tex* t, SDL_FRect r);

    SDL_Renderer* renderer_;
    const UiAssets& assets_;
    float scale_ = 1;
    std::optional<SDL_FPoint> fixedPointer_;
    std::vector<std::pair<SDL_FRect, int>> helpButtons_;  // this frame's
    const ItemArchive* map_ = nullptr;
    std::array<const ItemArchive*, 4> nations_{};
    const Palette* mapPalette_ = nullptr;
    const BobSet* jobs_ = nullptr;
    std::unordered_map<std::uint64_t, Tex> bobCache_;
    // The pictures made so far: by archive, index, colour and greying (a
    // glyph by its font size and character, with no archive).
    struct TexKey {
        const void* archive;
        std::size_t index;
        int color;
        bool grey;
        bool operator==(const TexKey&) const = default;
    };
    struct TexKeyHash {
        std::size_t operator()(const TexKey& k) const {
            std::size_t h = std::hash<const void*>()(k.archive);
            h = h * 1000003u ^ std::hash<std::size_t>()(k.index);
            h = h * 1000003u ^ std::hash<int>()(k.color);
            return h * 2u + (k.grey ? 1u : 0u);
        }
    };
    std::unordered_map<TexKey, Tex, TexKeyHash> cache_;
    // The UI palette with every colour turned to its grey (disabled buttons).
    Palette grey_{};
};

}  // namespace s2
