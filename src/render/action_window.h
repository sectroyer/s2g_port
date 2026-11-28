// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/text.h"
#include "render/ui.h"
#include "sim/game.h"

#include <optional>
#include <vector>

namespace s2 {

// The game's activity window (156) on a node, in tabs: build (with a tab per
// size the node takes: huts, houses, castles, or mines), erect a flag, the
// player's flag (build a road, remove it, a geologist, a scout), dig up the
// road, the display options (on any node). Clicking a choice gives the
// command.
class ActionWindow : public Movable {
public:
    void open(const Game& game, int player, NodePos node, float x, float y);
    // On an enemy's military building, headquarters or harbour: the attack tab
    // (how many, strong or weak, attack).
    void openAttack(const Game& game, int player, NodePos target, float x, float y);
    // At the end of a road being laid out: the game's road-building buttons
    // (erect a flag there, if one may stand; stop building the road).
    void openRoadEnd(const Game& game, int player, NodePos end, float x, float y);
    void close() { open_ = false; }
    // The screen in UI pixels: the window is kept inside it (it opens where
    // it was asked for and grows downwards with its tabs).
    void setScreen(float w, float h);
    bool isOpen() const { return open_; }

    // Mouse in UI pixels.
    void hover(float x, float y);
    // A click inside the window: the command to give, if a choice was made;
    // `inside` tells whether the click belonged to the window.
    std::optional<Command> click(float x, float y, bool* inside);

    // The display options' choices, which the window cannot do itself: the
    // last one clicked (once).
    enum class Display { None, Observe, Names, Home, BuildRoad, BuildWaterWay, FinishRoad, StopRoad };
    Display takeDisplay() { Display d = display_; display_ = Display::None; return d; }
    NodePos node() const { return node_; }

    // `names`: NAMES.ENG (the buildings), `texts`: ONGAME.ENG.
    void draw(Ui& ui, int nation, const TextArchive* names, const TextArchive* texts = nullptr);

private:
    enum class Tab { Build, Flag, FlagNode, CutRoad, Display, Attack, RoadEnd };
    enum class Size { Hut, House, Castle, Mine };
    struct Choice {
        int type;  // building type; -1 erect the flag, -2 dig up the road, -3 observe, -4 names, -5 home;
                   // the flag's: -20 build a road, -21 remove it, -22 geologist, -23 scout, -24 a water way;
                   // building a road: -30 erect a flag at its end, -31 stop
        SDL_FRect r;
    };
    void layout();
    void keepOnScreen();
    bool shore_ = false;  // water next to the node: a landing flag instead of a flag
    void moveBy(float dx, float dy);
    float movedX_ = 0, movedY_ = 0;  // how much of the title bar's drag is applied
    SDL_FRect tabRect(int i) const { return {frame_.x + 10 + 36 * static_cast<float>(i), frame_.y + 20, 36, 45}; }
    SDL_FRect sizeRect(int i) const { return {frame_.x + 10 + 36 * static_cast<float>(i), frame_.y + 65, 36, 45}; }

    SDL_FRect frame_{};
    std::vector<Tab> tabs_;
    std::vector<Size> sizes_;
    std::vector<std::vector<int>> buildings_;  // per size tab
    std::size_t tab_ = 0, size_ = 0;
    std::vector<Choice> choices_;  // of the tab shown
    std::vector<int> flagChoices_;  // the flag tab's buttons
    NodePos node_{};
    int player_ = 0;
    int hovered_ = -1;
    bool open_ = false;
    float screenW_ = 0, screenH_ = 0;
    Display display_ = Display::None;
    const Game* game_ = nullptr;  // for the attack: the soldiers available
    int count_ = 1;
    bool strong_ = true;
    int available() const;
};

}  // namespace s2
