#include "render/statistics_window.h"

#include <algorithm>
#include <string>

namespace s2 {

namespace {

constexpr int kBackGreen = 4, kBackStone = 0;
// IO.DAT icons of the statistics, in Stat order.
constexpr std::array<int, kStats> kStatIcon = {167, 168, 169, 170, 171, 172, 173, 217};
// The time spans, as the samples cover them (40 samples, 180 steps each at
// the finest scale; about 20 steps a second at normal speed).
constexpr std::array<const char*, kStatScales> kScaleLabel = {"15 m", "1 h", "4 h", "16 h"};

bool hit(SDL_FRect r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

}  // namespace

SDL_FRect StatisticsWindow::frame(float sw, float sh) const {
    float h = Ui::kTitleHeight + 6 + kGraphH + 8 + 2 * 30 + 4 + 22 + 6 + Ui::kBottomHeight;
    return {std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - h) / 2), kW, h};
}

SDL_FRect StatisticsWindow::graph(SDL_FRect f) {
    return {f.x + Ui::kSideWidth + 6, f.y + Ui::kTitleHeight + 6, f.w - 2 * Ui::kSideWidth - 12, kGraphH};
}

SDL_FRect StatisticsWindow::statButton(SDL_FRect f, int i) {
    SDL_FRect g = graph(f);
    return {g.x + static_cast<float>(i % 4) * 56, g.y + g.h + 8 + static_cast<float>(i / 4) * 30, 52, 28};
}

SDL_FRect StatisticsWindow::scaleButton(SDL_FRect f, int i) {
    SDL_FRect g = graph(f);
    return {g.x + static_cast<float>(i) * 56, g.y + g.h + 8 + 2 * 30 + 4, 52, 22};
}

void StatisticsWindow::draw(Ui& ui, const Game& game, float sw, float sh) {
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    ui.window(f, "");
    SDL_FRect g = graph(f);
    ui.button(g, kBackStone, true);
    const SDL_FRect area{g.x + 4, g.y + 14, g.w - 8, g.h - 18};
    // The players who have played (any sample with land).
    const auto si = static_cast<std::size_t>(stat_);
    const auto& scale = static_cast<std::size_t>(scale_);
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
    top = std::max<u32>(top, 1);
    ui.text(g.x + 4, g.y + 3, std::to_string(top), Ui::FontSize::Small);
    for (int p = 0; p < 8; ++p) {
        if (!shown[static_cast<std::size_t>(p)]) continue;
        const auto& h = game.statistics(p).history[scale];
        const int colour = 128 + 4 * (p % 7) + 1;
        auto at = [&](std::size_t i) {
            // Newest sample on the right.
            float x = area.x + area.w - area.w * static_cast<float>(i) / static_cast<float>(kStatSamples - 1);
            float y = area.y + area.h - area.h * static_cast<float>(h[i].value[si]) / static_cast<float>(top);
            return SDL_FPoint{x, y};
        };
        const std::size_t n = game.statistics(p).samples[scale];
        for (std::size_t i = 0; i + 1 < n; ++i) {
            SDL_FPoint a = at(i), b = at(i + 1);
            ui.line(a.x, a.y, b.x, b.y, colour);
        }
    }
    for (int i = 0; i < kStats; ++i) {
        SDL_FRect r = statButton(f, i);
        const bool on = static_cast<int>(stat_) == i;
        ui.button(r, on ? kBackGreen : kBackStone, on);
        ui.ioIcon(kStatIcon[static_cast<std::size_t>(i)], r);
    }
    for (int i = 0; i < kStatScales; ++i) {
        SDL_FRect r = scaleButton(f, i);
        const bool on = scale_ == i;
        ui.button(r, on ? kBackGreen : kBackStone, on);
        const char* label = kScaleLabel[static_cast<std::size_t>(i)];
        ui.text(r.x + (r.w - ui.textWidth(label)) / 2, r.y + 5, label);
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
    for (int i = 0; i < kStats; ++i)
        if (hit(statButton(f, i), x, y)) stat_ = static_cast<Stat>(i);
    for (int i = 0; i < kStatScales; ++i)
        if (hit(scaleButton(f, i), x, y)) scale_ = i;
}

}  // namespace s2
