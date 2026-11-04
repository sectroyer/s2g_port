// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/text.h"
#include "render/ui.h"
#include "sim/game.h"

#include <optional>

namespace s2 {

// The player's economy settings in one window with three pages: the
// distribution of wares to buildings, the transport order and the tools the
// metalworks makes. Changes come back as commands for the game.
class SettingsWindow : public Movable {
public:
    enum class Page { Distribution, Transport, Tools, Military };

    void open(Page page) { open_ = true, page_ = page; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void setGroup(int group) { group_ = group; }

    // `names`: NAMES.ENG; `texts`: ONGAME.ENG (the military page's labels).
    void draw(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* names, const TextArchive* texts, float sw, float sh);
    // A click: the command it makes, if any; `inside` tells whether the click
    // belonged to the window.
    std::optional<Command> click(float x, float y, const Game& game, int viewer, float sw, float sh, bool* inside);

private:
    static constexpr float kW = 300, kRow = 16, kContent = 14 * kRow;
    SDL_FRect frame(float sw, float sh) const;
    // Inner left edge and width of the page's sliders.
    static SDL_FRect slider(SDL_FRect f, int row, float top);
    float contentTop(SDL_FRect f) const;
    static SDL_FRect tab(SDL_FRect f, int i);
    static SDL_FRect militarySlider(SDL_FRect f, int k, float top);
    static SDL_FRect groupTab(SDL_FRect f, int i);
    static SDL_FRect moveButton(SDL_FRect f, int i);

    bool open_ = false;
    Page page_ = Page::Distribution;
    int group_ = 0;     // distribution group shown
    int selected_ = 0;  // transport rank selected
};

}  // namespace s2
