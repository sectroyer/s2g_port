// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/text.h"
#include "render/ui.h"
#include "sim/game.h"

#include <optional>
#include <vector>

namespace s2 {

// The window for a building or a flag the player clicked: what is in the
// building, built from the live game state every frame, and buttons for
// what can be done with it.
class InfoWindow : public Movable {
public:
    enum class Action { BuildRoad, RemoveFlag, Demolish, Attack, SendGeologist, NextPage, ShipMode, Expedition, Production, StoreOut, StoreNot, SelectAll, SendScout, ReserveLess, ReserveMore, Help };

    void openBuilding(u16 building, float x, float y);
    void openFlag(u16 flag, float x, float y);
    void close() { kind_ = Kind::None; }
    void setPage(int page) { page_ = page >= 0 && page < 3 ? page : 0; }
    bool isOpen() const { return kind_ != Kind::None; }
    u16 building() const { return building_; }
    u16 flag() const { return flag_; }
    // A storehouse: the page shown (0 wares, 1 people, 2 the headquarters'
    // reserve) and the items selected on it.
    int page() const { return page_; }
    // ReserveLess / ReserveMore: the rank (0..4).
    int reserveRank() const { return reserveRank_; }
    const std::array<bool, 31>& selection() const { return selected_; }

    void draw(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* names, const TextArchive* texts = nullptr);
    // A click: the action of a button, if one was hit; `inside` tells whether
    // the click belonged to the window.
    std::optional<Action> click(float x, float y, const Game& game, int viewer, bool* inside);

private:
    enum class Kind { None, Building, Flag };
    struct Button {
        Action action;
        int icon;  // IO.DAT
        SDL_FRect r;
    };
    // Lays out the window for the current state; fills buttons_.
    void layout(const Game& game, int viewer);

    Kind kind_ = Kind::None;
    int page_ = 0;  // a storehouse: 0 wares, 1 people, 2 the reserve
    int reserveRank_ = 0;
    // The reserve page: a rank's minus (0) or plus (1) button.
    SDL_FRect reserveButton(int rank, int plus) const;
    std::array<bool, 31> selected_{};
    // A storehouse's item i on the page (its icon and count).
    SDL_FRect itemRect(int i) const;
    u16 building_ = 0xFFFF, flag_ = 0xFFFF;
    float x_ = 0, y_ = 0;
    SDL_FRect frame_{};
    std::vector<Button> buttons_;
};

}  // namespace s2
