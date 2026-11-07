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

void MessageWindow::draw(Ui& ui, const TextArchive& texts, const TextArchive* ongame, float sw, float sh) {
    if (queue_.empty()) return;
    const MissionMessage& m = queue_.front();
    constexpr int kPicture = 234;  // Octavius with his sword
    constexpr float kLine = 14;
    const SDL_FRect f = frame(sw, sh);
    ui.window(f, ongame ? textAt(*ongame, 180) : std::string());
    // The picture 30 pixels from the bottom right; the text from (20, 30) beside it.
    const SDL_FPoint pic = ui.ioSize(kPicture);
    ui.ioIcon(kPicture, {f.x + f.w - pic.x - 30, f.y + f.h - pic.y - 30, pic.x, pic.y});
    const float inner = f.w - 40 - pic.x;
    std::vector<std::string> lines = wrap(ui, textAt(texts, m.textA), inner);
    lines.emplace_back();
    for (auto& l : wrap(ui, textAt(texts, m.textA + 1), inner)) lines.push_back(std::move(l));
    float y = f.y + 30;
    for (const auto& l : lines) {
        if (y > f.y + f.h - 70) break;
        ui.text(f.x + 20, y, l), y += kLine;
    }
    const SDL_FRect b = continueButton(f, m.final);
    ui.button(b, 0);
    const std::string label = ongame ? textAt(*ongame, 144) : std::string("OK");
    ui.text(b.x + (b.w - ui.textWidth(label)) / 2, b.y + 4, label);
    if (m.final) {
        const SDL_FRect e = endButton(f);
        ui.button(e, 2);  // red
        const std::string end = ongame ? textAt(*ongame, 145) : std::string("End");
        ui.text(e.x + (e.w - ui.textWidth(end)) / 2, e.y + 4, end);
    }
}

bool MessageWindow::click(float x, float y, float sw, float sh) {
    if (queue_.empty()) return false;
    const bool final = queue_.front().final;
    const SDL_FRect b = continueButton(frame(sw, sh), final);
    if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) pop();
    else if (final) {
        const SDL_FRect e = endButton(frame(sw, sh));
        if (x >= e.x && x < e.x + e.w && y >= e.y && y < e.y + e.h) pop(), end_ = true;
    }
    return true;
}

bool MessageWindow::close() {
    if (queue_.empty()) return false;
    pop();
    return true;
}

}  // namespace s2
