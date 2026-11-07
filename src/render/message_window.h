// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/text.h"
#include "render/ui.h"
#include "sim/mission.h"

#include <algorithm>
#include <deque>
#include <optional>
#include <utility>

namespace s2 {

// Mission messages, one after another, in the game's diary window (title
// 180): the story text and the goal from the mission's text file ('@'
// breaks lines), Octavius (IO.DAT 234) at the bottom right and *Continue*
// (144), which closes it.
class MessageWindow {
public:
    void push(MissionMessage m) { queue_.push_back(m); }
    bool isOpen() const { return !queue_.empty(); }
    // `texts`: the mission's; `ongame`: ONGAME.ENG (the title and the button).
    void draw(Ui& ui, const TextArchive& texts, const TextArchive* ongame, float screenW, float screenH);
    // A click while a message is shown: true (the window takes it); on
    // *Continue* the message closes. The winning message has *End* (145)
    // too: it closes it and asks for the chapter's end (takeEnd()).
    bool click(float x, float y, float screenW, float screenH);
    bool takeEnd() { return std::exchange(end_, false); }
    // Return or Esc: the message closes.
    bool close();
    // The last message shown, once more (the post's "Mission" button).
    bool reshow() {
        if (!last_ || isOpen()) return false;
        queue_.push_back(*last_);
        return true;
    }

private:
    static constexpr float kW = 600, kH = 440;
    static SDL_FRect frame(float sw, float sh) { return {std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - kH) / 2), kW, kH}; }
    // The game's places: Continue alone in the middle; with End, Continue
    // 150 left of the middle and End 50 right of it, 100 x 20.
    static SDL_FRect continueButton(SDL_FRect f, bool final) { return {f.x + f.w / 2 - (final ? 150 : 50), f.y + f.h - 50, 100, 20}; }
    static SDL_FRect endButton(SDL_FRect f) { return {f.x + f.w / 2 + 50, f.y + f.h - 50, 100, 20}; }
    bool end_ = false;
    std::deque<MissionMessage> queue_;
    std::optional<MissionMessage> last_;
    void pop() { last_ = queue_.front(), queue_.pop_front(); }
};

}  // namespace s2
