#pragma once

#include "render/ui.h"

#include <optional>

namespace s2 {

// The bar at the bottom of the screen (RESOURCE.DAT `dskbobic`, 236x40) with
// four buttons.
class MenuBar {
public:
    enum class Action { Map, Quality, Stock, Home };

    // Screen size in UI pixels.
    void draw(Ui& ui, float screenW, float screenH);
    std::optional<Action> click(float x, float y, float screenW, float screenH) const;
    bool contains(float x, float y, float screenW, float screenH) const;

private:
    static constexpr float kW = 236, kH = 40;
    static SDL_FRect frame(float screenW, float screenH) { return {(screenW - kW) / 2, screenH - kH, kW, kH}; }
    static SDL_FRect slot(SDL_FRect f, int i) { return {f.x + 47 + static_cast<float>(i) * 36.5f, f.y + 6, 35, 32}; }
};

}  // namespace s2
