// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/text.h"
#include "render/ui.h"
#include "sim/world.h"

#include <optional>

namespace s2 {

// The game's observation window (158): a second, small view of the map that
// stays on its place, drawn into the window by the map view. Its buttons
// along the bottom: zoom, follow the figure nearest the middle, go there
// with the main view, and a bigger or smaller window.
class ObservationWindow : public Movable {
public:
    enum class Action { Follow, GoTo };
    void open(SDL_FPoint center, float x, float y) { open_ = true, center_ = center, x_ = x, y_ = y, follow_ = 0xFFFF, dx = dy = 0; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }

    SDL_FRect frame() const { return moved({x_, y_, kSizes[size_][0], kSizes[size_][1]}); }
    SDL_FRect view() const {  // the map part, inside the frame
        const SDL_FRect f = frame();
        return {f.x + Ui::kSideWidth, f.y + Ui::kTitleHeight, f.w - 2 * Ui::kSideWidth, f.h - Ui::kTitleHeight - Ui::kBottomHeight};
    }
    // What it shows: its middle (in nodes), the zoom (1 = the game's size).
    SDL_FPoint center() const { return center_; }
    void setCenter(SDL_FPoint c) { center_ = c; }
    float zoom() const { return kZooms[zoom_]; }
    u16 following() const { return follow_; }
    void follow(u16 figure) { follow_ = figure; }
    // Who is followed (a figure's slot is taken by another one once it is
    // gone): its job and player, and where it was last seen.
    struct Followed {
        int job = -1, player = -1;
        int x = 0, y = 0;
    };
    Followed& followed() { return followed_; }

    // The window with `map` (the view drawn at view()'s size in pixels) inside.
    void draw(Ui& ui, const TextArchive* texts, SDL_Texture* map);
    std::optional<Action> click(float x, float y, bool* inside);

private:
    static constexpr float kSizes[3][2] = {{260, 190}, {300, 250}, {340, 310}};
    static constexpr float kZooms[5] = {1.0f, 1.3f, 1.6f, 1.9f, 2.3f};
    SDL_FRect button(int i) const {
        const SDL_FRect f = frame();
        return {f.x + f.w / 2 - 72 + 36 * static_cast<float>(i), f.y + f.h - 50, 36, 36};
    }
    bool open_ = false;
    float x_ = 40, y_ = 40;
    SDL_FPoint center_{};
    int size_ = 0, zoom_ = 0;
    u16 follow_ = 0xFFFF;
    Followed followed_;
};

}  // namespace s2
