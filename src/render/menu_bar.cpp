// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/menu_bar.h"

namespace s2 {

namespace {
// IO.DAT icons: the map, a house (building quality), a storehouse (the main
// selection), a magnifier (back to the headquarters).
constexpr int kIcons[4] = {66, 68, 24, 36};
constexpr int kBack = 4;
}  // namespace

void MenuBar::draw(Ui& ui, float sw, float sh) {
    SDL_FRect f = frame(sw, sh);
    for (int i = 0; i < 4; ++i) {
        SDL_FRect s = slot(f, i);
        ui.button(s, kBack);
        ui.ioIcon(kIcons[i], s);
        // ONGAME.ENG 208 open the map, 505 building sites, 175 main selection, 258 to the headquarters.
        static constexpr int kTips[4] = {208, 505, 175, 258};
        if (texts_) ui.tip(s, gameTextOf(kTips[i]));
    }
    ui.resourcePicture("dskbobic", f.x, f.y);
    // The post: a pigeon on a branch (IO.DAT 59), lit while a letter is new
    // (60, blinking), the bare branch without letters (62).
    SDL_FRect p = postSlot(f);
    ui.button(p, kBack);
    const bool blink = (SDL_GetTicks() / 500) % 2 == 0;
    ui.ioIcon(post_ == 0 ? 62 : post_ == 2 && blink ? 60 : 59, p);
    if (texts_) ui.tip(p, gameTextOf(179));
}

bool MenuBar::contains(float x, float y, float sw, float sh) const {
    SDL_FRect f = frame(sw, sh);
    SDL_FRect p = postSlot(f);
    return (x >= f.x && x < f.x + f.w && y >= f.y && y < f.y + f.h) || (x >= p.x && x < p.x + p.w && y >= p.y && y < p.y + p.h);
}

std::optional<MenuBar::Action> MenuBar::click(float x, float y, float sw, float sh) const {
    SDL_FRect f = frame(sw, sh);
    for (int i = 0; i < 4; ++i) {
        SDL_FRect s = slot(f, i);
        if (x >= s.x && x < s.x + s.w && y >= s.y && y < s.y + s.h) return static_cast<Action>(i);
    }
    SDL_FRect p = postSlot(f);
    if (x >= p.x && x < p.x + p.w && y >= p.y && y < p.y + p.h) return Action::Post;
    return std::nullopt;
}

}  // namespace s2
