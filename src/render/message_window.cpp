// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/message_window.h"

#include <string>
#include <vector>

namespace s2 {

namespace {

// Splits game text into lines no wider than `width`: a run of '@' starts a
// new paragraph (one empty line), words wrap.
std::vector<std::string> wrap(Ui& ui, const std::string& text, float width) {
    std::vector<std::string> lines;
    std::string line, word;
    auto flushWord = [&]() {
        if (word.empty()) return;
        std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && ui.textWidth(candidate) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        word.clear();
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (c == '@') {
            flushWord();
            while (i + 1 < text.size() && text[i + 1] == '@') ++i;
            lines.push_back(line);
            lines.emplace_back();
            line.clear();
        } else if (c == ' ') {
            flushWord();
        } else {
            word += c;
        }
    }
    flushWord();
    if (!line.empty()) lines.push_back(line);
    return lines;
}

std::string textAt(const TextArchive& t, int i) {
    if (i < 0 || static_cast<std::size_t>(i) >= t.strings.size() || !t.strings[static_cast<std::size_t>(i)]) return {};
    return *t.strings[static_cast<std::size_t>(i)];
}

}  // namespace

void MessageWindow::draw(Ui& ui, const TextArchive& texts, float sw, float sh) {
    if (queue_.empty()) return;
    const MissionMessage& m = queue_.front();
    constexpr float kW = 420, kLine = 14;
    const float inner = kW - 2 * Ui::kSideWidth - 16;
    std::vector<std::string> story = wrap(ui, textAt(texts, m.textA), inner);
    std::vector<std::string> goal = wrap(ui, textAt(texts, m.textA + 1), inner);
    float h = Ui::kTitleHeight + Ui::kBottomHeight + 16 + kLine * static_cast<float>(story.size() + goal.size() + 1);
    SDL_FRect f{(sw - kW) / 2, std::max(10.0f, (sh - h) / 2), kW, h};
    ui.window(f, "");
    float y = f.y + Ui::kTitleHeight + 8;
    for (const auto& l : story) ui.text(f.x + Ui::kSideWidth + 8, y, l), y += kLine;
    y += kLine;
    for (const auto& l : goal) ui.text(f.x + Ui::kSideWidth + 8, y, l, Ui::FontSize::Normal, 1), y += kLine;
}

bool MessageWindow::click() {
    if (queue_.empty()) return false;
    queue_.pop_front();
    return true;
}

}  // namespace s2
