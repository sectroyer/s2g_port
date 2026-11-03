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
    }
    ui.resourcePicture("dskbobic", f.x, f.y);
}

bool MenuBar::contains(float x, float y, float sw, float sh) const {
    SDL_FRect f = frame(sw, sh);
    return x >= f.x && x < f.x + f.w && y >= f.y && y < f.y + f.h;
}

std::optional<MenuBar::Action> MenuBar::click(float x, float y, float sw, float sh) const {
    SDL_FRect f = frame(sw, sh);
    for (int i = 0; i < 4; ++i) {
        SDL_FRect s = slot(f, i);
        if (x >= s.x && x < s.x + s.w && y >= s.y && y < s.y + s.h) return static_cast<Action>(i);
    }
    return std::nullopt;
}

}  // namespace s2
