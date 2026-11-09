// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/menu_bar.h"

#include <string>

namespace s2 {

namespace {
// IO.DAT icons: the globe (the map), four windows (the main selection), the
// coins with a cross (building sites); the post is a pigeon on a branch (59)
// while a new letter waits, else the bare branch (62).
constexpr int kIcons[3] = {50, 192, 83};
constexpr int kBack = 4;
// ONGAME.ENG 208 open the map, 175 main selection, 253 construction aid, 179 post.
constexpr int kTips[4] = {208, 175, 253, 179};
}  // namespace

void MenuBar::draw(Ui& ui, float sw, float sh) {
    const float old = ui.scale();
    ui.setScale(old * zoom_);
    sw /= zoom_, sh /= zoom_;
    SDL_FRect f = frame(sw, sh);
    ui.resourcePicture("dskbobic", f.x, f.y);
    for (int i = 0; i < 4; ++i) {
        SDL_FRect s = slot(f, i);
        ui.button(s, kBack);
        ui.ioIcon(i < 3 ? kIcons[i] : fresh_ ? 59 : 62, s);
        if (texts_) ui.tip(s, gameTextOf(kTips[i]));
    }
    // The number of letters, centred near the bottom of the post's button.
    if (letters_ > 0) {
        SDL_FRect p = slot(f, 3);
        const std::string n = std::to_string(letters_);
        ui.text(p.x + (p.w - ui.textWidth(n, Ui::FontSize::Small)) / 2, p.y + p.h - 10, n, Ui::FontSize::Small);
    }
    ui.setScale(old);
}

bool MenuBar::contains(float x, float y, float sw, float sh) const {
    x /= zoom_, y /= zoom_, sw /= zoom_, sh /= zoom_;
    SDL_FRect a = slot(frame(sw, sh), 0), b = slot(frame(sw, sh), 3);
    return x >= a.x && x < b.x + b.w && y >= a.y && y < a.y + a.h;
}

std::optional<MenuBar::Action> MenuBar::click(float x, float y, float sw, float sh) const {
    x /= zoom_, y /= zoom_, sw /= zoom_, sh /= zoom_;
    SDL_FRect f = frame(sw, sh);
    for (int i = 0; i < 4; ++i) {
        SDL_FRect s = slot(f, i);
        if (x >= s.x && x < s.x + s.w && y >= s.y && y < s.y + s.h) return static_cast<Action>(i);
    }
    return std::nullopt;
}

}  // namespace s2
