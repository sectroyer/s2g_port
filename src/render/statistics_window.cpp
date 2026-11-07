// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/statistics_window.h"

#include <algorithm>
#include <array>
#include <vector>
#include <string>

namespace s2 {

namespace {

constexpr int kBackGreen = 0, kBackStone = 0;  // the game's windows: grey stone
// IO.DAT icons of the statistics, in Stat order.
constexpr std::array<int, kStats> kStatIcon = {167, 168, 169, 170, 171, 172, 173, 217};
// One ware shown for each transport group, and the colour of its line.
// (food and weapons have the game's own pictures, io062 and io093: given as -IO index)
constexpr std::array<int, kTransportGroups> kGroupWare = {0, 1, 2, -80, 9, 10, 11, 12, 13, 14, 15, 20, -111, 30};
// The colour of each group's line (the game's group table).
constexpr std::array<int, kTransportGroups> kGroupColour = {128, 4, 58, 45, 109, 141, 121, 61, 27, 138, 41, 105, 143, 96};
constexpr SDL_FRect kDeselectAll{50, 264, 30, 28};  // io088, "Deselect all" (146)

bool hit(SDL_FRect r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

}  // namespace

// The general statistics are the game's window: 252 x 336, the players'
// portraits along the top, the graph on the parchment, eight statistic
// buttons and the four time spans; the ware statistics keep the port's layout.
SDL_FRect StatisticsWindow::frame(float sw, float sh) const {
    if (!wares_) return moved({std::max(4.0f, (sw - 252) / 2), std::max(4.0f, (sh - 336) / 2), 252, 336});
    if (wares_) return moved({std::max(4.0f, (sw - 252) / 2), std::max(4.0f, (sh - 310) / 2), 252, 310});
    float h = Ui::kTitleHeight + 6 + kGraphH + 8 + 2 * 30 + 4 + 22 + 6 + Ui::kBottomHeight;
    return moved({std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - h) / 2), kW, h});
}

SDL_FRect StatisticsWindow::graph(SDL_FRect f) const {
    if (!wares_) return {f.x + 11, f.y + 84, 230, 162};
    if (wares_) return {f.x + 11, f.y + 24, 230, 160};
    return {f.x + Ui::kSideWidth + 6, f.y + Ui::kTitleHeight + 6, f.w - 2 * Ui::kSideWidth - 12, kGraphH};
}

SDL_FRect StatisticsWindow::statButton(SDL_FRect f, int i) const {
    if (!wares_) return {f.x + 18 + 27.0f * static_cast<float>(i), f.y + 250, 26, 30};
    SDL_FRect g = graph(f);
    return {g.x + static_cast<float>(i % 4) * 56, g.y + g.h + 8 + static_cast<float>(i / 4) * 30, 52, 28};
}

SDL_FRect StatisticsWindow::groupButton(SDL_FRect f, int i) const {
    return {f.x + 18 + 31.0f * static_cast<float>(i % 7), f.y + 193 + 35.0f * static_cast<float>(i / 7), 30, 30};
    SDL_FRect g = graph(f);
    return {g.x + static_cast<float>(i % 7) * 32, g.y + g.h + 8 + static_cast<float>(i / 7) * 30, 30, 28};
}

SDL_FRect StatisticsWindow::scaleButton(SDL_FRect f, int i) const {
    if (!wares_) return {f.x + 51 + 45.0f * static_cast<float>(i), f.y + 288, 43, 28};
    if (wares_) return {f.x + 82 + 38.0f * static_cast<float>(i), f.y + 264, 36, 28};
    SDL_FRect g = graph(f);
    return {g.x + static_cast<float>(i) * 48, g.y + g.h + 8 + 2 * 30 + 4, 44, 22};  // (room for the help button)
}

void StatisticsWindow::draw(Ui& ui, const Game& game, int viewer, const TextArchive* texts, const std::array<int, 7>& leaders, float sw, float sh) {
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    const std::size_t title = wares_ ? 178 : 185;
    ui.window(f, texts && title < texts->strings.size() && texts->strings[title] ? *texts->strings[title] : std::string(), this);
    if (wares_) ui.helpButtonAt({f.x + 18, f.y + 262, 30, 32}, 1001);  // the game's help
    else ui.helpButtonAt({f.x + 18, f.y + 288, 30, 32}, 1003);
    auto gameText = [&](std::size_t i) { return texts && i < texts->strings.size() && texts->strings[i] ? *texts->strings[i] : std::string(); };
    if (!wares_) {
        // The players along the top: each one's portrait (33 x 46; its
        // allies' colours in its corner), under it a strip of its colour
        // with "#1" for the player, "Comp" for a computer, "---" for one out.
        static constexpr int kPortrait[12] = {30, 18, 19, 28, 23, 22, 21, 20, 27, 25, 29, 24};
        std::vector<int> players;
        for (const auto& hq : game.headquarters())
            if (hq.player >= 0 && hq.player < 7 && std::find(players.begin(), players.end(), hq.player) == players.end()) players.push_back(hq.player);
        std::sort(players.begin(), players.end());
        std::array<int, 8> buildings{};
        for (const Building& b : game.buildings())
            if (b.used) ++buildings[static_cast<std::size_t>(b.player & 7)];
        float x = f.x + 126 - 33.0f * static_cast<float>(players.size()) / 2;
        for (int p : players) {
            const int l = leaders[static_cast<std::size_t>(p)];
            if (l >= 0 && l < 12) ui.ioIcon(233 + kPortrait[l], {x, f.y + 21, 33, 46});
            float ax = x + 1;
            for (int q : players)
                if (q != p && game.friends(p, q)) ui.fill({ax, f.y + 22, 4, 6}, 129 + 4 * q), ax += 5;
            ui.fill({x, f.y + 67, 33, 12}, 129 + 4 * p);
            const std::string label = !buildings[static_cast<std::size_t>(p)] ? "---" : p == viewer ? "#1" : "Comp";
            ui.text(x + (33 - ui.textWidth(label, Ui::FontSize::Small)) / 2, f.y + 69, label, Ui::FontSize::Small);
            x += 33;
        }
    }
    SDL_FRect g = graph(f);
    if (wares_) ui.button(g, kBackStone, true);
    const SDL_FRect area{g.x + 4, g.y + 14, g.w - 8, g.h - 18};
    const auto sc = static_cast<std::size_t>(scale_);
    auto lineAt = [&](std::size_t i, u32 value, u32 top) {
        float x = area.x + area.w - area.w * static_cast<float>(i) / static_cast<float>(kStatSamples - 1);
        float y = area.y + area.h - area.h * static_cast<float>(value) / static_cast<float>(top);
        return SDL_FPoint{x, y};
    };
    if (wares_) {
        const PlayerStatistics& ps = game.statistics(viewer);
        const std::size_t n = ps.samples[sc];
        u32 top = 1;
        for (std::size_t i = 0; i < n; ++i)
            for (int gr = 0; gr < kTransportGroups; ++gr)
                if (groups_ >> gr & 1) top = std::max<u32>(top, ps.history[sc][i].produced[static_cast<std::size_t>(gr)]);
        ui.text(g.x + 4, g.y + 3, std::to_string(top), Ui::FontSize::Small);
        for (int gr = 0; gr < kTransportGroups; ++gr) {
            if (!(groups_ >> gr & 1)) continue;
            const auto gi = static_cast<std::size_t>(gr);
            for (std::size_t i = 0; i + 1 < n; ++i) {
                SDL_FPoint a = lineAt(i, ps.history[sc][i].produced[gi], top), b = lineAt(i + 1, ps.history[sc][i + 1].produced[gi], top);
                ui.line(a.x, a.y, b.x, b.y, kGroupColour[gi]);
            }
        }
        for (int gr = 0; gr < kTransportGroups; ++gr) {
            SDL_FRect r = groupButton(f, gr);
            const bool on = groups_ >> gr & 1;
            ui.button(r, on ? kBackGreen : kBackStone, on);
            const int ware = kGroupWare[static_cast<std::size_t>(gr)];
            if (ware < 0) ui.ioIcon(-ware, r);
            else ui.wareIcon(ware, r);
            ui.fill({r.x, r.y - 5, r.w, 4}, kGroupColour[static_cast<std::size_t>(gr)]);  // the group's line colour
        }
        {
            const SDL_FRect r{f.x + kDeselectAll.x, f.y + kDeselectAll.y, kDeselectAll.w, kDeselectAll.h};
            ui.button(r, kBackStone);
            ui.ioIcon(106, r);
            ui.tip(r, gameText(146));
        }
        for (int i = 0; i < kStatScales; ++i) {
            SDL_FRect r = scaleButton(f, i);
            const bool on = scale_ == i;
            ui.button(r, on ? kBackGreen : kBackStone, on);
            const std::string label = gameText(static_cast<std::size_t>(310 + i));
            ui.text(r.x + (r.w - ui.textWidth(label, Ui::FontSize::Small)) / 2, r.y + 9, label, Ui::FontSize::Small);
        }
        return;
    }
    // The game's graph, in the panel's pixels on the parchment (iobob_00), in
    // colour 26: the statistic's name centred at y 20, the time axis from x 25
    // to 203 at y 120 with its labels at y 124, the value axis at x 203 up to
    // y 40 (ticks at 40 and 80) with the largest value written to its left
    // at y 38; each player a line two pixels thick in its colour, the newest
    // sample at the right, 4.56 pixels apart, y = 118 − 80 · value / largest.
    constexpr int kInk = 26;
    const float px = g.x, py = g.y;
    ui.ioIcon(228, g);
    const auto si = static_cast<std::size_t>(stat_);
    const auto scale = static_cast<std::size_t>(scale_);
    {
        const std::string name = gameText(520 + si);
        ui.text(px + (g.w - ui.textWidth(name)) / 2, py + 20 - 5, name, Ui::FontSize::Normal, kInk);
    }
    ui.line(px + 25, py + 120, px + 203, py + 120, kInk);
    ui.line(px + 203, py + 123, px + 203, py + 40, kInk);
    ui.line(px + 200, py + 80, px + 203, py + 80, kInk);
    ui.line(px + 200, py + 40, px + 203, py + 40, kInk);
    static constexpr int kStep[kStatScales] = {3, 10, 60, 240}, kLabels[kStatScales] = {6, 7, 5, 5};
    const int labels = kLabels[scale];
    for (int i = 0; i < labels; ++i) {
        const std::string t = std::to_string(-kStep[scale] * (labels - 1 - i));
        const float x = px + 25 + static_cast<float>(i * (17800 / (labels - 1)) / 100);
        ui.text(x - ui.textWidth(t) / 2, py + 124, t, Ui::FontSize::Normal, kInk);
        if (i < labels - 1) ui.line(x, py + 121, x, py + 122, kInk);
    }
    // The players who have played (any sample with land).
    u32 top = 0;
    std::array<bool, 8> shown{};
    for (int p = 0; p < 8; ++p) {
        const PlayerStatistics& ps = game.statistics(p);
        for (std::size_t i = 0; i < ps.samples[scale]; ++i) {
            const StatSample& s = ps.history[scale][i];
            if (s.value[static_cast<std::size_t>(Stat::Land)] || s.value[static_cast<std::size_t>(Stat::Buildings)]) shown[static_cast<std::size_t>(p)] = true;
            top = std::max(top, s.value[si]);
        }
    }
    if (stat_ == Stat::Productivity) top = 100;
    {
        const std::string t = std::to_string(top);
        ui.text(px + 203 - ui.textWidth(t) - 4, py + 38 - 10, t, Ui::FontSize::Normal, kInk);
    }
    top = std::max<u32>(top, 1);
    for (int p = 0; p < 8; ++p) {
        if (!shown[static_cast<std::size_t>(p)]) continue;
        const auto& h = game.statistics(p).history[scale];
        const int colour = 128 + 4 * (p % 7);
        auto at = [&](std::size_t i) {
            const float x = px + 25 + 4.56f * static_cast<float>(kStatSamples - 1 - static_cast<int>(i));
            const float y = py + 118 - 80.0f * static_cast<float>(h[i].value[si]) / static_cast<float>(top);
            return SDL_FPoint{x, y};
        };
        const std::size_t n = std::min<std::size_t>(game.statistics(p).samples[scale], kStatSamples);
        for (std::size_t i = 0; i + 1 < n; ++i) {
            const SDL_FPoint a = at(i + 1), b = at(i);
            ui.line(a.x, a.y, b.x, b.y, colour);
            ui.line(a.x, a.y + 1, b.x, b.y + 1, colour);
        }
    }
    for (int i = 0; i < kStats; ++i) {
        SDL_FRect r = statButton(f, i);
        const bool on = static_cast<int>(stat_) == i;
        ui.button(r, on ? kBackGreen : kBackStone, on);
        ui.ioIcon(kStatIcon[static_cast<std::size_t>(i)], r);
        ui.tip(r, gameText(static_cast<std::size_t>(520 + i)));
    }
    for (int i = 0; i < kStatScales; ++i) {
        SDL_FRect r = scaleButton(f, i);
        const bool on = scale_ == i;
        ui.button(r, on ? kBackGreen : kBackStone, on);
        // The game's time span texts (310..313).
        const std::string label = gameText(static_cast<std::size_t>(310 + i));
        ui.text(r.x + (r.w - ui.textWidth(label, Ui::FontSize::Small)) / 2, r.y + 9, label, Ui::FontSize::Small);
    }
}

void StatisticsWindow::click(float x, float y, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (!*inside) return;
    if (hit(Ui::closeButton(f), x, y)) {
        close();
        return;
    }
    for (int i = 0; i < kStatScales; ++i)
        if (hit(scaleButton(f, i), x, y)) scale_ = i;
    if (wares_) {
        for (int gr = 0; gr < kTransportGroups; ++gr)
            if (hit(groupButton(f, gr), x, y)) groups_ = static_cast<u16>(groups_ ^ (1u << gr));
        if (hit({f.x + kDeselectAll.x, f.y + kDeselectAll.y, kDeselectAll.w, kDeselectAll.h}, x, y)) groups_ = 0;
        return;
    }
    for (int i = 0; i < kStats; ++i)
        if (hit(statButton(f, i), x, y)) stat_ = static_cast<Stat>(i);
    for (int i = 0; i < kStatScales; ++i)
        if (hit(scaleButton(f, i), x, y)) scale_ = i;
}

}  // namespace s2
