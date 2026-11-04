// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/text.h"
#include "render/ui.h"
#include "sim/mission.h"

#include <deque>

namespace s2 {

// Mission messages, one after another: the story text and the goal, from the
// mission's text file ('@' breaks lines). A click closes the message.
class MessageWindow {
public:
    void push(MissionMessage m) { queue_.push_back(m); }
    bool isOpen() const { return !queue_.empty(); }
    void draw(Ui& ui, const TextArchive& texts, float screenW, float screenH);
    // A click anywhere closes the message shown; true if one was shown.
    bool click();

private:
    std::deque<MissionMessage> queue_;
};

}  // namespace s2
