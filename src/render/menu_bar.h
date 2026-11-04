// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/text.h"
#include "render/ui.h"

#include <optional>

namespace s2 {

// The bar at the bottom of the screen (RESOURCE.DAT `dskbobic`, 236x40) with
// four buttons.
class MenuBar {
public:
    enum class Action { Map, Quality, Menu, Home, Post };
    // The post's pigeon next to the bar: 0 no letters, 1 letters, 2 a new one.
    void setPost(int state) { post_ = state; }
    // The game texts, for the buttons' tooltips.
    void setTexts(const TextArchive* t) { texts_ = t; }

    // Screen size in UI pixels.
    void draw(Ui& ui, float screenW, float screenH);
    std::optional<Action> click(float x, float y, float screenW, float screenH) const;
    bool contains(float x, float y, float screenW, float screenH) const;

private:
    static constexpr float kW = 236, kH = 40;
    static SDL_FRect frame(float screenW, float screenH) { return {(screenW - kW) / 2, screenH - kH, kW, kH}; }
    static SDL_FRect slot(SDL_FRect f, int i) { return {f.x + 47 + static_cast<float>(i) * 36.5f, f.y + 6, 35, 32}; }
    static SDL_FRect postSlot(SDL_FRect f) { return {f.x + f.w + 4, f.y + 4, 40, 34}; }
    int post_ = 0;
    const TextArchive* texts_ = nullptr;
    std::string gameTextOf(int i) const {
        return texts_ && static_cast<std::size_t>(i) < texts_->strings.size() && texts_->strings[static_cast<std::size_t>(i)] ? *texts_->strings[static_cast<std::size_t>(i)] : std::string{};
    }
};

}  // namespace s2
