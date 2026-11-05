// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/text.h"
#include "render/ui.h"
#include "sim/game.h"

namespace s2 {

// The statistics window: one of the game's eight statistics over one of four
// time spans, a line per player in the player's colour. In its ware mode
// (the ware statistics) it shows the viewer's wares made, a line per chosen
// ware group.
class StatisticsWindow : public Movable {
public:
    void open() { open_ = true, wares_ = false; }
    void openWares() { open_ = true, wares_ = true; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void show(Stat stat, int scale) { stat_ = stat, scale_ = scale; }

    // `texts`: ONGAME.ENG (the title: 185 general statistics, 178 ware
    // statistics); `leaders`: each player's leader (NAMES 250 + leader), for
    // the general statistics' portraits.
    void draw(Ui& ui, const Game& game, int viewer, const TextArchive* texts, const std::array<int, 7>& leaders, float sw, float sh);
    // A click; `inside` tells whether it belonged to the window.
    void click(float x, float y, float sw, float sh, bool* inside);

private:
    static constexpr float kW = 260, kGraphH = 120;
    SDL_FRect frame(float sw, float sh) const;
    SDL_FRect graph(SDL_FRect f) const;
    SDL_FRect statButton(SDL_FRect f, int i) const;
    SDL_FRect scaleButton(SDL_FRect f, int i) const;
    SDL_FRect groupButton(SDL_FRect f, int i) const;

    bool open_ = false;
    Stat stat_ = Stat::Land;
    int scale_ = 0;
    bool wares_ = false;
    u16 groups_ = 1;  // ware groups shown (bits)
};

}  // namespace s2
