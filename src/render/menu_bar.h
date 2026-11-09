// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/text.h"
#include "render/ui.h"

#include <optional>

namespace s2 {

// The bar at the bottom of the screen (RESOURCE.DAT `dskbobic`, 236x40) with
// four buttons 37 px apart: the map, the main selection, the building sites
// and the post.
class MenuBar {
public:
    enum class Action { Map, Menu, Quality, Post };
    // The post: the number of letters, and whether a new one came.
    void setPost(int letters, bool fresh) { letters_ = letters, fresh_ = fresh; }
    // The game texts, for the buttons' tooltips.
    void setTexts(const TextArchive* t) { texts_ = t; }

    // Drawn this much larger than the rest of the interface (touch screens).
    void setZoom(float k) { zoom_ = k; }
    // Its height in UI pixels (pop-up windows stay above it).
    float height() const { return kH * zoom_; }
    // Screen size in UI pixels.
    void draw(Ui& ui, float screenW, float screenH);
    std::optional<Action> click(float x, float y, float screenW, float screenH) const;
    bool contains(float x, float y, float screenW, float screenH) const;

private:
    static constexpr float kW = 236, kH = 40;
    static SDL_FRect frame(float screenW, float screenH) { return {(screenW - kW) / 2, screenH - kH, kW, kH}; }
    static SDL_FRect slot(SDL_FRect f, int i) { return {f.x + kW / 2 - 74 + static_cast<float>(i) * 37, f.y + kH - 36, 37, 34}; }
    float zoom_ = 1;
    int letters_ = 0;
    bool fresh_ = false;
    const TextArchive* texts_ = nullptr;
    std::string gameTextOf(int i) const {
        return texts_ && static_cast<std::size_t>(i) < texts_->strings.size() && texts_->strings[static_cast<std::size_t>(i)] ? *texts_->strings[static_cast<std::size_t>(i)] : std::string{};
    }
};

}  // namespace s2
