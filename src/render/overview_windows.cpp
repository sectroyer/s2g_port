#include "render/overview_windows.h"

#include <algorithm>
#include <array>
#include <string>

namespace s2 {

namespace {

constexpr int kBackGreen = 4, kBackStone = 0;
constexpr int kJobIcons = 2300;  // map archive: one picture per job

std::string gameText(const TextArchive* t, std::size_t i) {
    if (t && i < t->strings.size() && t->strings[i]) return *t->strings[i];
    return {};
}

bool hit(SDL_FRect r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

bool closeHit(SDL_FRect f, float x, float y) { return hit(Ui::closeButton(f), x, y); }

// The main selection's buttons: IO.DAT icon of each item.
constexpr std::array<int, 11> kMenuIcon = {134, 198, 137, 166, 135, 132, 93, 136, 133, 175, 37};

// Building types shown, in the game's menu order of the building groups.
constexpr std::array<int, 31> kTypesShown = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 25, 26, 27, 28, 29, 30, 31};

}  // namespace

SDL_FRect MainMenuWindow::button(SDL_FRect f, int i) {
    const float x0 = f.x + Ui::kSideWidth + 4, y0 = f.y + Ui::kTitleHeight + 4;
    if (i == static_cast<int>(Item::Options)) return {x0, y0 + 4 * 48 + 8, kW - 2 * Ui::kSideWidth - 8, 32};
    return {x0 + static_cast<float>(i % 3) * 58, y0 + static_cast<float>(i / 3) * 48, 54, 44};
}

void MainMenuWindow::draw(Ui& ui, const TextArchive* texts, float sw, float sh) {
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, 175));
    for (int i = 0; i < static_cast<int>(kMenuIcon.size()); ++i) {
        SDL_FRect r = button(f, i);
        const bool active = i != static_cast<int>(Item::Ships);
        ui.button(r, active ? kBackGreen : kBackStone);
        ui.ioIcon(kMenuIcon[static_cast<std::size_t>(i)], r);
    }
}

std::optional<MainMenuWindow::Item> MainMenuWindow::click(float x, float y, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return std::nullopt;
    SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (!*inside) return std::nullopt;
    if (closeHit(f, x, y)) {
        close();
        return std::nullopt;
    }
    for (int i = 0; i < static_cast<int>(kMenuIcon.size()); ++i)
        if (hit(button(f, i), x, y) && i != static_cast<int>(Item::Ships)) {
            close();
            return static_cast<Item>(i);
        }
    return std::nullopt;
}

void InventoryWindow::draw(Ui& ui, const Game& game, int viewer, const TextArchive* texts, float sw, float sh) {
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, 148));
    Inventory total;
    for (const Building& b : game.buildings())
        if (b.used && b.finished && b.player == viewer && buildingType(b.type).category() == 2) {
            for (std::size_t k = 0; k < total.wares.size(); ++k) total.wares[k] += b.stock.wares[k];
            for (std::size_t k = 0; k < total.people.size(); ++k) total.people[k] += b.stock.people[k];
        }
    const float x0 = f.x + Ui::kSideWidth + 6, y0 = f.y + Ui::kTitleHeight + 6;
    const int n = page_ == 0 ? kWareTypes : kJobTypes;
    for (int i = 0; i < n; ++i) {
        float cx = x0 + static_cast<float>(i % 4) * 52, cy = y0 + static_cast<float>(i / 4) * 22;
        const auto k = static_cast<std::size_t>(i);
        if (page_ == 0) ui.wareIcon(i, {cx, cy, 20, 22});
        else ui.mapIcon(kJobIcons + i, {cx, cy, 20, 22});
        ui.text(cx + 22, cy + 4, std::to_string(page_ == 0 ? total.wares[k] : total.people[k]), Ui::FontSize::Small);
    }
    SDL_FRect r = pageButton(f);
    ui.button(r, kBackGreen);
    if (page_ == 0) ui.ioIcon(20, r);  // a settler: the people
    else ui.wareIcon(1, r);
}

void InventoryWindow::click(float x, float y, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (!*inside) return;
    if (closeHit(f, x, y)) close();
    else if (hit(pageButton(f), x, y)) page_ ^= 1;
}

void BuildingsWindow::draw(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* texts, float sw, float sh) {
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, productivity_ ? 147 : 142));
    std::array<int, 32> done{}, sites{}, prodSum{}, prodCount{};
    for (const Building& b : game.buildings()) {
        if (!b.used || b.player != viewer) continue;
        auto t = static_cast<std::size_t>(b.type);
        (b.finished ? done : sites)[t]++;
        if (b.finished) prodSum[t] += b.productivity, ++prodCount[t];
    }
    const float x0 = f.x + Ui::kSideWidth + 4, y0 = f.y + Ui::kTitleHeight + 4;
    int shown = 0;
    for (int t : kTypesShown) {
        const auto k = static_cast<std::size_t>(t);
        if (productivity_ && buildingType(t).category() != 1) continue;
        const float cx = x0 + static_cast<float>(shown % 5) * 55, cy = y0 + static_cast<float>(shown / 5) * 44;
        ++shown;
        ui.buildingIcon(nation, buildingType(t).gfx(), {cx, cy, 52, 32});
        std::string label;
        if (productivity_) label = prodCount[k] ? std::to_string(prodSum[k] / prodCount[k]) + "%" : "-";
        else label = std::to_string(done[k]) + (sites[k] ? " (" + std::to_string(sites[k]) + ")" : "");
        ui.text(cx + (52 - ui.textWidth(label, Ui::FontSize::Small)) / 2, cy + 32, label, Ui::FontSize::Small);
    }
}

void BuildingsWindow::click(float x, float y, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (*inside && closeHit(f, x, y)) close();
}

// Texts (ONGAME.ENG) of the options: save, load, effects, music, picture
// options (full screen), back to the main menu, quit.
void OptionsWindow::draw(Ui& ui, const TextArchive* texts, float sw, float sh) {
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, 389));
    constexpr std::array<int, 7> kText = {128, 129, 220, 222, 252, 211, 125};
    for (int i = 0; i < 7; ++i) {
        SDL_FRect r = button(f, i);
        // The switches show their state: green on, stone off.
        const bool* toggle = i == 2 ? &effects_ : i == 3 ? &music_ : i == 4 ? &fullscreen_ : nullptr;
        ui.button(r, !toggle || *toggle ? kBackGreen : kBackStone, toggle && *toggle);
        std::string label = gameText(texts, static_cast<std::size_t>(kText[static_cast<std::size_t>(i)]));
        ui.text(r.x + (r.w - ui.textWidth(label, Ui::FontSize::Small)) / 2, r.y + 8, label, Ui::FontSize::Small);
    }
}

std::optional<OptionsWindow::Item> OptionsWindow::click(float x, float y, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return std::nullopt;
    SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (!*inside) return std::nullopt;
    if (closeHit(f, x, y)) {
        close();
        return std::nullopt;
    }
    for (int i = 0; i < 7; ++i)
        if (hit(button(f, i), x, y)) return static_cast<Item>(i);
    return std::nullopt;
}

}  // namespace s2
