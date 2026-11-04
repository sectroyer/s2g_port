// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/text.h"
#include "render/ui.h"
#include "sim/game.h"

#include <optional>
#include <vector>

namespace s2 {

// The window that opens on a free node of the player's land: a flag, and every
// building that fits there, as the game's icons. Clicking one gives the
// command to place it.
class ActionWindow {
public:
    void open(const Game& game, int player, NodePos node, float x, float y);
    void close() { open_ = false; }
    bool isOpen() const { return open_; }

    // Mouse in UI pixels.
    void hover(float x, float y);
    // A click inside the window: the command to give, if a choice was made;
    // `inside` tells whether the click belonged to the window.
    std::optional<Command> click(float x, float y, bool* inside);

    void draw(Ui& ui, int nation, const TextArchive* names);

private:
    struct Entry {
        int type;  // building type, or -1 for a flag
        SDL_FRect r;
    };
    SDL_FRect frame_{};
    std::vector<Entry> entries_;
    NodePos node_{};
    int player_ = 0;
    int hovered_ = -1;
    bool open_ = false;

    static constexpr int kColumns = 5;
    static constexpr float kCellW = 44, kCellH = 38, kPad = 4;
};

}  // namespace s2
