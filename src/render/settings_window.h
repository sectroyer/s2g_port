// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/text.h"
#include "render/ui.h"
#include "sim/game.h"

#include <optional>
#include <vector>

namespace s2 {

// The player's economy settings, in the game's four windows: the
// distribution of wares to buildings (title 174, 226 x 256), the military
// settings (176, 168 x 298), the tools the metalworks makes (184, 166 x 432)
// and the transport order (189, 166 x 333). Values move with the - and +
// buttons by the game's steps; the bars only show them. Changes come back as
// commands for the game.
class SettingsWindow : public Movable {
public:
    enum class Page { Distribution, Transport, Tools, Military };

    void open(Page page) { open_ = true, page_ = page, selected_ = 4; }  // the game selects the fifth place
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void setGroup(int group) { group_ = group; }

    // `names`: NAMES.ENG; `texts`: ONGAME.ENG.
    void draw(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* names, const TextArchive* texts, float sw, float sh);
    // A click: the commands it makes (the default button makes several);
    // `inside` tells whether the click belonged to the window.
    std::vector<Command> click(float x, float y, const Game& game, int viewer, float sw, float sh, bool* inside);

private:
    SDL_FRect frame(float sw, float sh) const;

    bool open_ = false;
    Page page_ = Page::Distribution;
    int group_ = 0;     // distribution group shown
    int selected_ = 4;  // transport place selected
};

}  // namespace s2
