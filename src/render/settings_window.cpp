// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/settings_window.h"

#include <algorithm>
#include <string>

namespace s2 {

namespace {

constexpr int kBackStone = 0;  // the game's windows' buttons: grey stone
// IO icons (ioNNN = IO.DAT NNN + 18).
constexpr int kIconDefault = 191;  // io173 ("Use default values", 543)
constexpr int kTipDefault = 543;

std::string gameName(const TextArchive* names, std::size_t i) {
    if (names && i < names->strings.size() && names->strings[i]) return *names->strings[i];
    return {};
}

bool hit(SDL_FRect r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }
SDL_FRect in(SDL_FRect f, SDL_FRect r) { return {f.x + r.x, f.y + r.y, r.w, r.h}; }

// A bar: a sunken frame filled to the value, red below 15, yellow below 50,
// green from 50 (the game's palette 0x89, 5, 45).
void drawBar(Ui& ui, SDL_FRect r, int value) {
    ui.button(r, kBackStone, true);
    const int v = std::clamp(value, 0, 100);
    const float w = (r.w - 6) * static_cast<float>(v) / 100.0f;
    if (w >= 1) ui.fill({r.x + 3, r.y + 3, w, r.h - 6}, v < 15 ? 0x89 : v < 50 ? 5 : 45);
}

void iconButton(Ui& ui, SDL_FRect r, int icon, const std::string& tip, bool pressed = false) {
    ui.button(r, kBackStone, pressed);
    ui.ioIcon(icon, r);
    ui.tip(r, tip);
}

void centred(Ui& ui, SDL_FRect r, const std::string& t, Ui::FontSize size) {
    const float h = size == Ui::FontSize::Small ? 9 : 11;
    ui.text(r.x + (r.w - ui.textWidth(t, size)) / 2, r.y + (r.h - h) / 2, t, size);
}

struct Layout {
    float w, h;
    int title, help;
    SDL_FRect helpButton, defaultButton;
};
constexpr Layout kLayout[4] = {
    {226, 256, 174, 1006, {16, 209, 30, 32}, {178, 208, 30, 32}},  // distribution
    {166, 333, 189, 1009, {18, 285, 30, 30}, {60, 285, 48, 30}},   // transport
    {166, 432, 184, 1005, {18, 384, 30, 32}, {118, 384, 30, 32}},  // tools
    {168, 298, 176, 1002, {18, 250, 30, 32}, {120, 250, 30, 32}},  // military
};

// Distribution: the six groups' tabs (icon, name) and the rows.
constexpr int kGroupIcon[kDistributionGroups] = {80, 90, 81, 91, 82, 92};  // io062, io072, io063, io073, io064, io074
constexpr int kGroupText[kDistributionGroups] = {300, 303, 301, 304, 302, 305};
SDL_FRect distTab(int g) { return {11.0f + 34.0f * static_cast<float>(g), 21, 34, 34}; }
float distRow(int j) { return 78.0f + 34.0f * static_cast<float>(j); }
constexpr int kDistLess = 139, kDistMore = 138;  // io121, io120

// Military: per row the - and + icons and texts.
constexpr int kMilIcon[kMilitarySettings][2] = {{119, 120}, {121, 122}, {123, 124}, {209, 210}, {129, 130}, {127, 128}, {125, 126}};
constexpr int kMilText[kMilitarySettings][2] = {{500, 501}, {510, 511}, {512, 513}, {514, 515}, {516, 516}, {517, 517}, {518, 518}};
float milRow(int i) { return 25.0f + 32.0f * static_cast<float>(i); }

// Tools: - and + icons per tool (the hammer's pair is out of order).
constexpr int kToolIcon[kToolTypes][2] = {{141, 140}, {145, 144}, {147, 146}, {149, 148}, {143, 142}, {151, 150},
                                          {153, 152}, {155, 154}, {157, 156}, {159, 158}, {161, 160}, {163, 162}};
float toolRow(int i) { return 25.0f + 28.0f * static_cast<float>(i); }

// Transport: the 14 places as a zig-zag, and the moves.
SDL_FRect transportPlace(int i) {
    static constexpr float kX[6] = {20, 52, 84, 116, 84, 52};
    return {kX[i % 6], 25.0f + 17.0f * static_cast<float>(i), 30, 30};
}
constexpr int kMoveIcon[4] = {215, 33, 34, 216};  // io197 top, io015 up, io016 down, io198 bottom
SDL_FRect transportMove(int i) { return {118, 235.0f + 20.0f * static_cast<float>(i), 30, 20}; }
// A group's picture: its ware, or the game's food and weapons icons.
constexpr int kGroupWare[kTransportGroups] = {0, 1, 2, -80, 9, 10, 11, 12, 13, 14, 15, 20, -111, 30};

}  // namespace

SDL_FRect SettingsWindow::frame(float sw, float sh) const {
    const Layout& l = kLayout[static_cast<int>(page_)];
    return moved({std::max(4.0f, sw - l.w - 20), std::max(4.0f, (sh - l.h) / 2), l.w, l.h});
}

void SettingsWindow::draw(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* names, const TextArchive* texts, float sw, float sh) {
    if (!open_) return;
    (void)nation;
    const PlayerSettings& s = game.settings(viewer);
    const SDL_FRect f = frame(sw, sh);
    const Layout& l = kLayout[static_cast<int>(page_)];
    ui.window(f, gameName(texts, static_cast<std::size_t>(l.title)), this);
    if (page_ != Page::Military) ui.stripes(f);  // the game's distribution, transport and tools
    ui.helpButtonAt(in(f, l.helpButton), l.help);
    iconButton(ui, in(f, l.defaultButton), kIconDefault, gameName(texts, kTipDefault));
    switch (page_) {
        case Page::Distribution: {
            for (int g = 0; g < kDistributionGroups; ++g)
                iconButton(ui, in(f, distTab(g)), kGroupIcon[g], gameName(texts, static_cast<std::size_t>(kGroupText[g])));
            centred(ui, in(f, {15, 53, 200, 20}), gameName(texts, static_cast<std::size_t>(kGroupText[group_])), Ui::FontSize::Normal);
            const DistributionGroup& d = kDistribution[static_cast<std::size_t>(group_)];
            for (int j = 0; j < d.count; ++j) {
                const u8 b = d.building[static_cast<std::size_t>(j)];
                const std::string name = b == kConstruction ? gameName(texts, 306) : gameName(names, 50u + b);
                const float y = distRow(j);
                iconButton(ui, in(f, {25, y, 26, 26}), kDistLess, name);
                drawBar(ui, in(f, {53, y + 6, 120, 16}), s.distribution[static_cast<std::size_t>(group_)][static_cast<std::size_t>(j)]);
                iconButton(ui, in(f, {176, y, 26, 26}), kDistMore, name);
                ui.label(in(f, {53, y - 4, 120, 16}), name, Ui::FontSize::Small);  // the game's label 10 above the bar
            }
            break;
        }
        case Page::Military:
            for (int i = 0; i < kMilitarySettings; ++i) {
                const float y = milRow(i);
                iconButton(ui, in(f, {17, y, 26, 26}), kMilIcon[i][0], gameName(texts, static_cast<std::size_t>(kMilText[i][0])));
                drawBar(ui, in(f, {45, y + 4, 76, 16}), s.military[static_cast<std::size_t>(i)]);
                iconButton(ui, in(f, {124, y, 26, 26}), kMilIcon[i][1], gameName(texts, static_cast<std::size_t>(kMilText[i][1])));
            }
            break;
        case Page::Tools:
            for (int i = 0; i < kToolTypes; ++i) {
                const float y = toolRow(i);
                const std::string name = gameName(names, static_cast<std::size_t>(kFirstTool + i));
                iconButton(ui, in(f, {15, y, 26, 26}), kToolIcon[i][0], name);
                drawBar(ui, in(f, {43, y + 4, 80, 16}), s.tools[static_cast<std::size_t>(i)]);
                iconButton(ui, in(f, {126, y, 26, 26}), kToolIcon[i][1], name);
            }
            // The help line: what the pointer is over.
            centred(ui, in(f, {11, 364, 144, 16}), ui.currentTip(), Ui::FontSize::Normal);
            break;
        case Page::Transport:
            for (int i = 0; i < kTransportGroups; ++i) {
                const int g = s.transportGroupAt(i);
                if (g < 0) continue;
                const SDL_FRect r = in(f, transportPlace(i));
                ui.button(r, kBackStone, i == selected_);
                const int w = kGroupWare[static_cast<std::size_t>(g)];
                if (w < 0) ui.ioIcon(-w, r);
                else ui.wareIcon(w, r);
                ui.tip(r, gameName(names, static_cast<std::size_t>(180 + g)));
            }
            for (int i = 0; i < 4; ++i) iconButton(ui, in(f, transportMove(i)), kMoveIcon[i], gameName(texts, static_cast<std::size_t>(261 + i)));
            break;
    }
}

std::vector<Command> SettingsWindow::click(float x, float y, const Game& game, int viewer, float sw, float sh, bool* inside) {
    std::vector<Command> out;
    *inside = false;
    if (!open_) return out;
    const SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (!*inside) return out;
    if (hit(Ui::closeButton(f), x, y)) {
        close();
        return out;
    }
    const PlayerSettings& s = game.settings(viewer);
    const PlayerSettings d = PlayerSettings::defaults();
    const bool reset = hit(in(f, kLayout[static_cast<int>(page_)].defaultButton), x, y);
    auto step = [](int v, int by) { return std::clamp(v + by, 0, 100); };
    switch (page_) {
        case Page::Distribution: {
            for (int g = 0; g < kDistributionGroups; ++g)
                if (hit(in(f, distTab(g)), x, y)) {
                    group_ = g;
                    return out;
                }
            const DistributionGroup& dg = kDistribution[static_cast<std::size_t>(group_)];
            for (int j = 0; j < dg.count; ++j) {
                const int v = s.distribution[static_cast<std::size_t>(group_)][static_cast<std::size_t>(j)];
                if (reset) out.push_back(cmd::SetDistribution{viewer, group_, j, d.distribution[static_cast<std::size_t>(group_)][static_cast<std::size_t>(j)]});
                else if (hit(in(f, {25, distRow(j), 26, 26}), x, y)) out.push_back(cmd::SetDistribution{viewer, group_, j, step(v, -10)});
                else if (hit(in(f, {176, distRow(j), 26, 26}), x, y)) out.push_back(cmd::SetDistribution{viewer, group_, j, step(v, 10)});
            }
            break;
        }
        case Page::Military:
            for (int i = 0; i < kMilitarySettings; ++i) {
                const int v = s.military[static_cast<std::size_t>(i)], by = kMilitaryStep[static_cast<std::size_t>(i)];
                if (reset) out.push_back(cmd::SetMilitary{viewer, i, d.military[static_cast<std::size_t>(i)]});
                else if (hit(in(f, {17, milRow(i), 26, 26}), x, y)) out.push_back(cmd::SetMilitary{viewer, i, step(v, -by)});
                else if (hit(in(f, {124, milRow(i), 26, 26}), x, y)) out.push_back(cmd::SetMilitary{viewer, i, step(v, by)});
            }
            break;
        case Page::Tools:
            for (int i = 0; i < kToolTypes; ++i) {
                const int v = s.tools[static_cast<std::size_t>(i)];
                if (reset) out.push_back(cmd::SetTool{viewer, i, d.tools[static_cast<std::size_t>(i)]});
                else if (hit(in(f, {15, toolRow(i), 26, 26}), x, y)) out.push_back(cmd::SetTool{viewer, i, step(v, -10)});
                else if (hit(in(f, {126, toolRow(i), 26, 26}), x, y)) out.push_back(cmd::SetTool{viewer, i, step(v, 10)});
            }
            break;
        case Page::Transport: {
            if (reset) {
                // Each place in turn gets its default group (moving swaps).
                for (int rank = 0; rank < kTransportGroups; ++rank)
                    for (int g = 0; g < kTransportGroups; ++g)
                        if (d.transport[static_cast<std::size_t>(g)] == rank) out.push_back(cmd::SetTransportRank{viewer, g, rank});
                return out;
            }
            for (int i = 0; i < kTransportGroups; ++i)
                if (hit(in(f, transportPlace(kTransportGroups - 1 - i)), x, y)) {  // the lower ones are drawn over the upper
                    selected_ = kTransportGroups - 1 - i;
                    return out;
                }
            for (int i = 0; i < 4; ++i) {
                if (!hit(in(f, transportMove(i)), x, y)) continue;
                const int to = i == 0 ? 0 : i == 1 ? selected_ - 1 : i == 2 ? selected_ + 1 : kTransportGroups - 1;
                if (to < 0 || to >= kTransportGroups || to == selected_) return out;
                // Top and bottom move it one place at a time, as the game does.
                const int g = s.transportGroupAt(selected_), dir = to < selected_ ? -1 : 1;
                for (int r = selected_ + dir; r != to + dir; r += dir) out.push_back(cmd::SetTransportRank{viewer, g, r});
                selected_ = to;
                return out;
            }
            break;
        }
    }
    return out;
}

}  // namespace s2
