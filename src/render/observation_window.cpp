// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/observation_window.h"

namespace s2 {

namespace {
// IO.DAT: zoom (a magnifier), follow (a camera), go there, bigger / smaller.
constexpr int kIconZoom = 36, kIconFollow = 43, kIconGoTo = 107, kIconBigger = 109, kIconSmaller = 108;
constexpr int kBackStone = 0;
// ONGAME.ENG: the title, change the zoom, follow the next man, go to.
constexpr int kTitle = 158, kTipZoom = 206, kTipFollow = 207, kTipGoTo = 219;

std::string textOf(const TextArchive* t, std::size_t i) {
    return t && i < t->strings.size() && t->strings[i] ? *t->strings[i] : std::string();
}
}  // namespace

void ObservationWindow::draw(Ui& ui, const TextArchive* texts, SDL_Texture* map) {
    if (!open_) return;
    const SDL_FRect f = frame();
    ui.window(f, textOf(texts, kTitle), this);
    if (map) ui.texture(map, view());
    // The centre's marker (map picture 23) while it follows nobody, as the game's second view draws it.
    if (map && follow_ == 0xFFFF) {
        const SDL_FRect v = view();
        ui.mapSprite(23, v.x + v.w / 2, v.y + v.h / 2);
    }
    static constexpr int kIcons[4] = {kIconZoom, kIconFollow, kIconGoTo, kIconBigger};
    static constexpr int kTips[4] = {kTipZoom, kTipFollow, kTipGoTo, -1};
    for (int i = 0; i < 4; ++i) {
        const SDL_FRect r = button(i);
        ui.button(r, kBackStone, i == 1 && follow_ != 0xFFFF);
        ui.ioIcon(i == 3 && size_ == 2 ? kIconSmaller : kIcons[i], r);
        if (kTips[i] >= 0) ui.tip(r, textOf(texts, static_cast<std::size_t>(kTips[i])));
    }
}

std::optional<ObservationWindow::Action> ObservationWindow::click(float x, float y, bool* inside) {
    const SDL_FRect f = frame();
    *inside = open_ && x >= f.x && x < f.x + f.w && y >= f.y && y < f.y + f.h;
    if (!*inside) return std::nullopt;
    auto hit = [&](SDL_FRect r) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; };
    if (hit(Ui::closeButton(f))) {
        close();
        return std::nullopt;
    }
    if (hit(button(0))) zoom_ = (zoom_ + 1) % 5;
    else if (hit(button(1))) {
        if (follow_ != 0xFFFF) follow_ = 0xFFFF;
        else return Action::Follow;
    } else if (hit(button(2))) return Action::GoTo;
    else if (hit(button(3))) {
        // Bigger (or back to small), keeping its middle where it was.
        const float w0 = kSizes[size_][0];
        size_ = (size_ + 1) % 3;
        x_ += (w0 - kSizes[size_][0]) / 2;
    }
    return std::nullopt;
}

}  // namespace s2
