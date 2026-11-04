#pragma once

#include "formats/text.h"
#include "render/ui.h"
#include "sim/game.h"

#include <optional>

namespace s2 {

// The main selection: a window of buttons that open the player's other
// windows.
class MainMenuWindow {
public:
    enum class Item { Distribution, Transport, Tools, Statistics, WareStatistics, Buildings, Inventory, Productivity, Military, Ships, Options };

    void open() { open_ = true; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void draw(Ui& ui, const TextArchive* texts, float sw, float sh);
    // The item clicked (the window closes then); `inside` tells whether the
    // click belonged to the window.
    std::optional<Item> click(float x, float y, float sw, float sh, bool* inside);

private:
    static constexpr float kW = 196, kH = 300;
    static SDL_FRect frame(float sw, float sh) { return {std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - kH) / 2), kW, kH}; }
    static SDL_FRect button(SDL_FRect f, int i);
    bool open_ = false;
};

// The options: save and load, sound effects and music on or off, full
// screen, back to the main menu, quit.
class OptionsWindow {
public:
    enum class Item { Save, Load, Effects, Music, Fullscreen, MainMenu, Quit };
    void open() { open_ = true; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void setState(bool effects, bool music, bool fullscreen) { effects_ = effects, music_ = music, fullscreen_ = fullscreen; }
    void draw(Ui& ui, const TextArchive* texts, float sw, float sh);
    std::optional<Item> click(float x, float y, float sw, float sh, bool* inside);

private:
    static constexpr float kW = 260, kH = 7 * 30 + 46;
    static SDL_FRect frame(float sw, float sh) { return {std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - kH) / 2), kW, kH}; }
    static SDL_FRect button(SDL_FRect f, int i) { return {f.x + Ui::kSideWidth + 6, f.y + Ui::kTitleHeight + 6 + static_cast<float>(i) * 30, kW - 2 * Ui::kSideWidth - 12, 26}; }
    bool open_ = false, effects_ = true, music_ = true, fullscreen_ = false;
};

// The inventory: wares or people in all of the player's storehouses
// together.
class InventoryWindow {
public:
    void open() { open_ = true, page_ = 0; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void draw(Ui& ui, const Game& game, int viewer, const TextArchive* texts, float sw, float sh);
    void click(float x, float y, float sw, float sh, bool* inside);

private:
    static constexpr float kW = 240, kH = 270;
    static SDL_FRect frame(float sw, float sh) { return {std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - kH) / 2), kW, kH}; }
    static SDL_FRect pageButton(SDL_FRect f) { return {f.x + Ui::kSideWidth + 6, f.y + f.h - Ui::kBottomHeight - 38, 36, 34}; }
    bool open_ = false;
    int page_ = 0;  // 0 wares, 1 people
};

// The player's buildings by type: how many (finished and under
// construction), or how productive each type is.
class BuildingsWindow {
public:
    void open(bool productivity) { open_ = true, productivity_ = productivity; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void draw(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* texts, float sw, float sh);
    void click(float x, float y, float sw, float sh, bool* inside);

private:
    static constexpr float kW = 300, kH = 345;
    static SDL_FRect frame(float sw, float sh) { return {std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - kH) / 2), kW, kH}; }
    bool open_ = false;
    bool productivity_ = false;
};

}  // namespace s2
