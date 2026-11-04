// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/settings_window.h"

#include <algorithm>
#include <string>

namespace s2 {

namespace {

constexpr int kBackGreen = 0, kBackStone = 0, kBackFill = 4;  // the game's windows: grey stone; bars filled green
constexpr int kHammer = 20;  // ware icon for construction sites
// One ware shown for each transport group.
constexpr std::array<int, kTransportGroups> kGroupWare = {0, 1, 2, 8, 9, 10, 11, 12, 13, 14, 15, 20, 28, 30};
// Page tabs: a ware icon each.
constexpr std::array<int, 4> kTabWare = {4, 0, 20, 28};
// The military page's labels (ONGAME.ENG): more recruits, stronger defence,
// more defenders, more attackers, inland, centre, border.
constexpr std::array<int, kMilitarySettings> kMilitaryText = {501, 511, 513, 515, 516, 517, 518};

std::string gameName(const TextArchive* names, std::size_t i) {
    if (names && i < names->strings.size() && names->strings[i]) return *names->strings[i];
    return {};
}

bool hit(SDL_FRect r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

// A slider: a stone groove with the value as a green bar.
void drawSlider(Ui& ui, SDL_FRect r, int value) {
    ui.button(r, kBackStone, true);
    float w = (r.w - 4) * static_cast<float>(std::clamp(value, 0, 100)) / 100.0f;
    if (w >= 1) ui.button({r.x + 2, r.y + 2, w, r.h - 4}, kBackFill);
}

int sliderValue(SDL_FRect r, float x) {
    return std::clamp(static_cast<int>((x - r.x - 2) * 100.0f / (r.w - 4) + 0.5f), 0, 100);
}

}  // namespace

SDL_FRect SettingsWindow::frame(float sw, float sh) const {
    float h = Ui::kTitleHeight + 6 + kContent + 6 + 36 + Ui::kBottomHeight;
    return moved({std::max(4.0f, sw - kW - 20), std::max(4.0f, (sh - h) / 2), kW, h});
}

float SettingsWindow::contentTop(SDL_FRect f) const { return f.y + Ui::kTitleHeight + 6; }

SDL_FRect SettingsWindow::slider(SDL_FRect f, int row, float top) {
    return {f.x + Ui::kSideWidth + 60, top + static_cast<float>(row) * kRow + 2, f.w - 2 * Ui::kSideWidth - 70, kRow - 4};
}

SDL_FRect SettingsWindow::militarySlider(SDL_FRect f, int k, float top) {
    return {f.x + Ui::kSideWidth + 6, top + static_cast<float>(k) * kRow * 2 + kRow - 2, f.w - 2 * Ui::kSideWidth - 12, kRow - 4};
}

SDL_FRect SettingsWindow::tab(SDL_FRect f, int i) {
    return {f.x + Ui::kSideWidth + 6 + static_cast<float>(i) * 40, f.y + f.h - Ui::kBottomHeight - 38, 36, 34};
}

SDL_FRect SettingsWindow::groupTab(SDL_FRect f, int i) {
    return {f.x + Ui::kSideWidth + 6 + static_cast<float>(i) * 38, f.y + Ui::kTitleHeight + 6, 34, 26};
}

SDL_FRect SettingsWindow::moveButton(SDL_FRect f, int i) {
    return {f.x + Ui::kSideWidth + 6 + 4 * 40 + 4 + static_cast<float>(i) * 40, f.y + f.h - Ui::kBottomHeight - 38, 36, 34};  // after the page buttons, left of the help button
}

void SettingsWindow::draw(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* names, const TextArchive* texts, float sw, float sh) {
    if (!open_) return;
    const PlayerSettings& s = game.settings(viewer);
    SDL_FRect f = frame(sw, sh);
    ui.window(f, "", this);
    ui.helpButton(f, page_ == Page::Distribution ? 1006 : page_ == Page::Transport ? 1009 : page_ == Page::Tools ? 1005 : 1002);  // the game's help
    const float x0 = f.x + Ui::kSideWidth + 6;
    float top = contentTop(f);
    switch (page_) {
        case Page::Distribution: {
            for (int g = 0; g < kDistributionGroups; ++g) {
                SDL_FRect r = groupTab(f, g);
                ui.button(r, g == group_ ? kBackGreen : kBackStone, g == group_);
                ui.wareIcon(kDistribution[static_cast<std::size_t>(g)].ware, r);
            }
            top += 36;
            const DistributionGroup& d = kDistribution[static_cast<std::size_t>(group_)];
            for (int k = 0; k < d.count; ++k) {
                const float y = top + static_cast<float>(k) * kRow * 2;
                const u8 b = d.building[static_cast<std::size_t>(k)];
                if (b == kConstruction) ui.wareIcon(kHammer, {x0, y, 20, kRow * 2});
                else ui.buildingIcon(nation, buildingType(b).gfx(), {x0 - 4, y, 50, kRow * 2});
                SDL_FRect r = slider(f, 0, y);
                ui.text(r.x, r.y - 1, b == kConstruction ? std::string() : gameName(names, 50u + b), Ui::FontSize::Small);
                r.y += kRow;
                drawSlider(ui, r, s.distribution[static_cast<std::size_t>(group_)][static_cast<std::size_t>(k)]);
            }
            break;
        }
        case Page::Transport:
            for (int rank = 0; rank < kTransportGroups; ++rank) {
                int g = s.transportGroupAt(rank);
                const float y = top + static_cast<float>(rank) * kRow;
                if (rank == selected_) ui.button({x0, y, f.w - 2 * Ui::kSideWidth - 12, kRow}, kBackGreen, true);
                ui.text(x0 + 2, y + 3, std::to_string(rank + 1), Ui::FontSize::Small);
                if (g >= 0) ui.wareIcon(kGroupWare[static_cast<std::size_t>(g)], {x0 + 20, y - 2, 20, kRow + 4});
                if (g >= 0) ui.text(x0 + 46, y + 3, gameName(names, static_cast<std::size_t>(kGroupWare[static_cast<std::size_t>(g)])), Ui::FontSize::Small);
            }
            for (int i = 0; i < 2; ++i) {
                SDL_FRect r = moveButton(f, i);
                ui.button(r, kBackGreen);
                ui.text(r.x + 13, r.y + 8, i == 0 ? "-" : "+", Ui::FontSize::Large);
            }
            break;
        case Page::Military:
            for (int k = 0; k < kMilitarySettings; ++k) {
                const float y = top + static_cast<float>(k) * kRow * 2;
                ui.text(x0, y + 1, gameName(texts, static_cast<std::size_t>(kMilitaryText[static_cast<std::size_t>(k)])), Ui::FontSize::Small);
                SDL_FRect r = militarySlider(f, k, top);
                drawSlider(ui, r, s.military[static_cast<std::size_t>(k)]);
            }
            break;
        case Page::Tools:
            for (int t = 0; t < kToolTypes; ++t) {
                const float y = top + static_cast<float>(t) * kRow;
                ui.wareIcon(kFirstTool + t, {x0, y - 2, 20, kRow + 4});
                drawSlider(ui, slider(f, t, top), s.tools[static_cast<std::size_t>(t)]);
            }
            break;
    }
    for (int i = 0; i < 4; ++i) {
        SDL_FRect r = tab(f, i);
        const bool on = static_cast<int>(page_) == i;
        ui.button(r, on ? kBackGreen : kBackStone, on);
        ui.wareIcon(kTabWare[static_cast<std::size_t>(i)], r);
    }
}

std::optional<Command> SettingsWindow::click(float x, float y, const Game& game, int viewer, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return std::nullopt;
    SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (!*inside) return std::nullopt;
    if (hit(Ui::closeButton(f), x, y)) {
        close();
        return std::nullopt;
    }
    for (int i = 0; i < 4; ++i)
        if (hit(tab(f, i), x, y)) {
            page_ = static_cast<Page>(i);
            return std::nullopt;
        }
    const PlayerSettings& s = game.settings(viewer);
    float top = contentTop(f);
    switch (page_) {
        case Page::Distribution: {
            for (int g = 0; g < kDistributionGroups; ++g)
                if (hit(groupTab(f, g), x, y)) {
                    group_ = g;
                    return std::nullopt;
                }
            top += 36;
            const DistributionGroup& d = kDistribution[static_cast<std::size_t>(group_)];
            for (int k = 0; k < d.count; ++k) {
                SDL_FRect r = slider(f, 0, top + static_cast<float>(k) * kRow * 2);
                r.y += kRow;
                if (hit(r, x, y)) return cmd::SetDistribution{viewer, group_, k, sliderValue(r, x)};
            }
            break;
        }
        case Page::Transport: {
            for (int i = 0; i < 2; ++i)
                if (hit(moveButton(f, i), x, y)) {
                    int to = selected_ + (i == 0 ? -1 : 1);
                    if (to < 0 || to >= kTransportGroups) return std::nullopt;
                    int g = s.transportGroupAt(selected_);
                    selected_ = to;
                    return cmd::SetTransportRank{viewer, g, to};
                }
            if (y >= top && y < top + kTransportGroups * kRow) selected_ = static_cast<int>((y - top) / kRow);
            break;
        }
        case Page::Military:
            for (int k = 0; k < kMilitarySettings; ++k) {
                SDL_FRect r = militarySlider(f, k, top);
                if (!hit(r, x, y)) continue;
                // The game moves these in steps.
                const int step = kMilitaryStep[static_cast<std::size_t>(k)];
                const int v = std::clamp((sliderValue(r, x) + step / 2) / step * step, 0, 100);
                return cmd::SetMilitary{viewer, k, v};
            }
            break;
        case Page::Tools:
            for (int t = 0; t < kToolTypes; ++t) {
                SDL_FRect r = slider(f, t, top);
                if (hit(r, x, y)) return cmd::SetTool{viewer, t, sliderValue(r, x)};
            }
            break;
    }
    return std::nullopt;
}

}  // namespace s2
