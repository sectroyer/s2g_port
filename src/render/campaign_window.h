// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "render/ui.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace s2 {

// The campaign: the missions with their maps' titles; those not yet opened
// up are greyed out. Clicking an open one chooses it.
class CampaignWindow : public Movable {
public:
    struct Mission {
        int number;         // MIS_nnnn.RTX
        std::string title;  // the map's title, in game encoding
        bool open;
    };
    void setMissions(std::vector<Mission> m) { missions_ = std::move(m); }
    void open() { open_ = true; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void draw(Ui& ui, float screenW, float screenH);
    // A click: the mission chosen, if any; `inside` tells whether it hit the window.
    std::optional<int> click(float x, float y, float screenW, float screenH, bool* inside) const;

private:
    SDL_FRect frame(float sw, float sh) const;
    std::vector<Mission> missions_;
    bool open_ = false;
    static constexpr float kW = 300, kRow = 24;
};

// Which missions are open, kept like the game's SAVE\MISSION.DAT: 30 bytes,
// '1' for an open mission (0..9 the Roman campaign).
struct CampaignProgress {
    std::array<bool, 30> open{};
    static CampaignProgress load(const std::string& path);
    bool save(const std::string& path) const;
};

}  // namespace s2
