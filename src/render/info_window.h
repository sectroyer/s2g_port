// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/text.h"
#include "render/ui.h"
#include "sim/game.h"

#include <optional>
#include <vector>

namespace s2 {

// The window of a building of the player's: what is in it, built from the
// live game state every frame, and buttons for what can be done with it.
class InfoWindow : public Movable {
public:
    enum class Action { Demolish, NextPage, ShipMode, Expedition, Production, StoreOut, StoreNot, SelectAll, ReserveLess, ReserveMore, Help, GoTo, StoreItem, StoreAll };

    void openBuilding(u16 building, float x, float y);
    void close() { open_ = false; }
    void setPage(int page) { page_ = page >= 0 && page < 3 ? page : 0; }
    bool isOpen() const { return open_; }
    u16 building() const { return building_; }
    // A storehouse: the page shown (0 wares, 1 people, 2 the headquarters'
    // reserve) and the setting its items' clicks change (as the game's two
    // switches: Building::kStoreOut or kStoreNot).
    int page() const { return page_; }
    u8 storeSetting() const { return storeMode_; }
    // StoreItem: the item clicked (its setting is switched); StoreAll: every
    // item of the page gets the setting on (storeAllOn) or off.
    int storeItem() const { return storeItem_; }
    bool storeAllOn() const { return storeAll_; }
    // ReserveLess / ReserveMore: the rank (0..4).
    int reserveRank() const { return reserveRank_; }

    void draw(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* names, const TextArchive* texts = nullptr);
    // A click: the action of a button, if one was hit; `inside` tells whether
    // the click belonged to the window.
    std::optional<Action> click(float x, float y, const Game& game, int viewer, bool* inside);

private:
    struct Button {
        Action action;
        int icon;  // IO.DAT
        SDL_FRect r;
        int tip = -1;  // ONGAME.ENG
    };
    // Lays out the window for the current state; fills buttons_.
    void layout(const Game& game, int viewer);
    // The player's own building, laid out as the game does.
    void layoutOwn(const Building& b);
    void drawOwn(Ui& ui, const Game& game, const Building& b, int nation, const TextArchive* names, const TextArchive* texts);
    void drawStore(Ui& ui, const Building& b, const TextArchive* names, const TextArchive* texts);

    bool open_ = false;
    int page_ = 0;  // a storehouse: 0 wares, 1 people, 2 the reserve
    int reserveRank_ = 0;
    // The reserve page: a rank's minus (0) or plus (1) button.
    SDL_FRect reserveButton(int rank, int plus) const;
    u8 storeMode_ = 2;  // Building::kStoreOut
    int storeItem_ = 0;
    bool storeAll_ = false;
    // A storehouse's item i on the page (the box it answers clicks in).
    SDL_FRect itemRect(int i) const;
    u16 building_ = 0xFFFF;
    float x_ = 0, y_ = 0;
    SDL_FRect frame_{};
    std::vector<Button> buttons_;
};

}  // namespace s2
