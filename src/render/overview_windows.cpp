// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/overview_windows.h"

#include <algorithm>
#include <array>
#include <span>
#include <string>

namespace s2 {

namespace {

// Button textures (IO.DAT, in pairs: see Ui::button): the game's windows
// use grey stone, the options green (kBackOptions), the volume bars a
// green fill.
constexpr int kBackGreen = 0, kBackStone = 0, kBackOptions = 6;

std::string gameText(const TextArchive* t, std::size_t i) {
    if (t && i < t->strings.size() && t->strings[i]) return *t->strings[i];
    return {};
}

bool hit(SDL_FRect r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

bool closeHit(SDL_FRect f, float x, float y) { return hit(Ui::closeButton(f), x, y); }

// The main selection as the game lays it out (190 x 238): per item (in the
// order of Item) its place, picture (ioNNN = IO.DAT NNN + 18) and name,
// a row of three 54 x 44, a row of four 40 x 44, a row of three, the game
// menu across the bottom; a help line names the one under the pointer.
struct MenuButton {
    SDL_FRect r;
    int icon, tip;
};
constexpr std::array<MenuButton, 11> kMenuButtons = {{
    {{12, 22, 54, 44}, 134, 139},    // io116 distribution
    {{68, 22, 54, 44}, 198, 260},    // io180 transport
    {{124, 22, 54, 44}, 137, 184},   // io119 tools
    {{12, 70, 40, 44}, 166, 185},    // io148 general statistics
    {{54, 70, 40, 44}, 135, 143},    // io117 ware statistics
    {{96, 70, 40, 44}, 132, 142},    // io114 buildings
    {{138, 70, 40, 44}, 214, 148},   // io196 inventory
    {{12, 118, 54, 44}, 136, 147},   // io118 productivity
    {{68, 118, 54, 44}, 133, 140},   // io115 military
    {{124, 118, 54, 44}, 175, 187},  // io157 ship register
    {{12, 183, 166, 32}, 37, 205},   // io019 game menu
}};


}  // namespace

SDL_FRect MainMenuWindow::button(SDL_FRect f, int i) {
    const SDL_FRect r = kMenuButtons[static_cast<std::size_t>(i)].r;
    return {f.x + r.x, f.y + r.y, r.w, r.h};
}

void MainMenuWindow::draw(Ui& ui, const TextArchive* texts, float sw, float sh) {
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, 175), this);
    ui.stripes(f);
    for (int i = 0; i < static_cast<int>(kMenuButtons.size()); ++i) {
        SDL_FRect r = button(f, i);
        ui.button(r, kBackGreen);
        ui.ioIcon(kMenuButtons[static_cast<std::size_t>(i)].icon, r);
        ui.tip(r, gameText(texts, static_cast<std::size_t>(kMenuButtons[static_cast<std::size_t>(i)].tip)));
    }
    const std::string tip = ui.currentTip();
    ui.text(f.x + 12 + (166 - ui.textWidth(tip, Ui::FontSize::Normal)) / 2, f.y + 166 + 1, tip, Ui::FontSize::Normal);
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
    for (int i = 0; i < static_cast<int>(kMenuButtons.size()); ++i)
        if (hit(button(f, i), x, y)) {
            close();
            return static_cast<Item>(i);
        }
    return std::nullopt;
}

SDL_FPoint InventoryWindow::item(int i) {
    const int block = i / 9, k = i % 9;
    const int x = k >= 4 ? 28 * (k - 4) : 28 * k + 14, y = 80 * block + (k >= 4 ? 40 : 0);
    return {static_cast<float>(x + 15), static_cast<float>(y + 21)};
}

// Each item: a frame, the ware's or job's picture and its count under it
// (red when none), in the game's order of the people; pointing at one
// names it on the help line.
void InventoryWindow::draw(Ui& ui, const Game& game, int viewer, const TextArchive* texts, const TextArchive* names, float sw, float sh) {
    if (!open_) return;
    static constexpr int kPeopleOrder[kJobTypes] = {0,  19, 20, 1,  3,  5,  2,  6,  4,  7,  13, 14, 8,  9,  10,
                                                    12, 11, 15, 18, 16, 17, 28, 21, 27, 29, 22, 23, 24, 25, 26};
    SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, 148), this);
    Inventory total;
    for (const Building& b : game.buildings())
        if (b.used && b.finished && b.player == viewer && buildingType(b.type).category() == 2) {
            for (std::size_t k = 0; k < total.wares.size(); ++k) total.wares[k] += b.stock.wares[k];
            for (std::size_t k = 0; k < total.people.size(); ++k) total.people[k] += b.stock.people[k];
        }
    const int n = page_ == 0 ? kWareTypes : kJobTypes;
    for (int i = 0; i < n; ++i) {
        const SDL_FPoint p = item(i);
        // The pictures are drawn in the item panel (from (11, 22)), 8 higher.
        const float x = f.x + 11 + p.x, y = f.y + 22 + p.y - 8;
        const int what = page_ == 0 ? i : kPeopleOrder[i];
        const auto k = static_cast<std::size_t>(what);
        ui.mapSprite(2298, x, y);
        ui.mapSprite(page_ == 0 ? 2250 + wareGraphic(what) : jobPicture(what), x, y);
        ui.mapSprite(2299, x, y + 18);
        const int count = page_ == 0 ? total.wares[k] : total.people[k];
        const std::string label = std::to_string(count);
        ui.text(x + 12 - ui.textWidth(label, Ui::FontSize::Small), y + 15, label, Ui::FontSize::Small, count ? Ui::kTextYellow : Ui::kTextRed);
        ui.tip({f.x + p.x, f.y + p.y, 28, 40}, gameText(names, static_cast<std::size_t>(page_ == 0 ? what : 120 + what)));
    }
    ui.helpButtonAt({f.x + 16, f.y + f.h - 47, 30, 32}, 1010);  // the game's help
    SDL_FRect r = pageButton(f);
    ui.button(r, 0);
    ui.ioIcon(84, r);  // io066
    ui.tip(r, gameText(texts, 502));
    const std::string tip = ui.currentTip();
    ui.text(f.x + 12 + (f.w - 24 - ui.textWidth(tip, Ui::FontSize::Normal)) / 2, f.y + 306, tip, Ui::FontSize::Normal);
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

// The game's productivity window: 20 building types in two columns of ten
// (cells 110 x 32 from (15, 18)), each its picture (30 x 32), name and a bar
// of its productivity (70 x 12); in a campaign a type not allowed yet shows
// io170 instead; a help line at the bottom.
void BuildingsWindow::drawProductivity(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* names, SDL_FRect f) {
    static constexpr int kTypes[20] = {0, 2, 3, 4, 5, 10, 11, 30, 6, 7, 9, 13, 14, 15, 17, 16, 18, 19, 20, 21};
    for (int i = 0; i < 20; ++i) {
        const int t = kTypes[i];
        const float cx = f.x + 15 + 110.0f * static_cast<float>(i / 10), cy = f.y + 18 + 32.0f * static_cast<float>(i % 10);
        if (game.mission().active && !game.buildingAllowed(viewer, t)) {
            ui.ioIcon(188, {cx, cy, 30, 32});  // io170
            continue;
        }
        const std::string name = gameText(names, static_cast<std::size_t>(50 + t));
        ui.buildingIcon(nation, buildingType(t).gfx(), {cx, cy, 30, 32});
        ui.tip({cx, cy, 103, 32}, name);
        ui.text(cx + 33, cy + 1, name, Ui::FontSize::Small);
        const SDL_FRect bar{cx + 33, cy + 12 + 2, 70, 12};
        ui.button(bar, 0, true);
        const int v = std::max(0, game.typeProductivity(viewer, t));
        const float w = (bar.w - 6) * static_cast<float>(std::clamp(v, 0, 100)) / 100.0f;
        if (w >= 1) ui.fill({bar.x + 3, bar.y + 3, w, bar.h - 6}, v < 15 ? 0x89 : v < 50 ? 5 : 45);
    }
    const std::string tip = ui.currentTip();
    ui.text(f.x + 12 + (f.w - 24 - ui.textWidth(tip, Ui::FontSize::Normal)) / 2, f.y + f.h - 34, tip, Ui::FontSize::Normal);
}

void BuildingsWindow::draw(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* texts, const TextArchive* names, float sw, float sh) {
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, productivity_ ? 147 : 142), this);
    if (productivity_) {
        ui.helpButton(f, 1008);
        drawProductivity(ui, game, viewer, nation, names, f);
        return;
    }
    ui.helpButtonAt({f.x + 18, f.y + f.h - 68, 30, 32}, 1008);  // the game's help
    std::array<int, 32> done{}, sites{};
    for (const Building& b : game.buildings()) {
        if (!b.used || b.player != viewer) continue;
        auto t = static_cast<std::size_t>(b.type);
        (b.finished ? done : sites)[t]++;
    }
    // The game's layout: 31 types in four columns of eight, the right one
    // first (x = 18 + 40 col, y = 20 + 39 row), in the game's order; a type
    // not allowed yet in a campaign shows io170. Under each, its count
    // (sites in brackets).
    static constexpr int kOrder[31] = {28, 31, 27, 26, 25, 29, 23, 22, 21, 20, 19, 18, 16, 15, 14, 13,
                                       12, 8,  17, 7,  9,  6,  10, 11, 30, 4,  3,  5,  2,  1,  0};
    for (int i = 0; i < 31; ++i) {
        const int t = kOrder[i];
        const auto k = static_cast<std::size_t>(t);
        const float cx = f.x + 18 + 40.0f * static_cast<float>(3 - i / 8), cy = f.y + 20 + 39.0f * static_cast<float>(i % 8);
        if (game.mission().active && !game.buildingAllowed(viewer, t)) {
            ui.ioIcon(188, {cx, cy, 32, 32});  // io170
            continue;
        }
        ui.buildingIcon(nation, buildingType(t).gfx(), {cx, cy, 32, 32});
        ui.tip({cx, cy, 32, 32}, gameText(names, static_cast<std::size_t>(50 + t)));
        const std::string label = std::to_string(done[k]) + (sites[k] ? " (" + std::to_string(sites[k]) + ")" : "");
        ui.text(cx + (32 - ui.textWidth(label, Ui::FontSize::Small)) / 2, cy + 30, label, Ui::FontSize::Small);
    }
    // The help line: what the pointer is over.
    const std::string tip = ui.currentTip();
    ui.text(f.x + 12 + (f.w - 24 - ui.textWidth(tip, Ui::FontSize::Normal)) / 2, f.y + f.h - 34, tip, Ui::FontSize::Normal);
}

void BuildingsWindow::click(float x, float y, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (*inside && closeHit(f, x, y)) close();
}

namespace {
// The game menu's places (from the window's top-left) and pictures (ioNNN
// = IO.DAT NNN + 18): four rows of a button and its label, the effects and
// music switches, the two players, the volumes and back to the main menu.
struct MenuRow {
    SDL_FRect button, label;
    int icon, text;
    OptionsWindow::Item item;
};
constexpr MenuRow kMenuRows[4] = {
    {{17, 108, 36, 36}, {55, 108, 162, 36}, 79, 182, OptionsWindow::Item::Keyboard},  // io061
    {{17, 148, 36, 36}, {55, 148, 162, 36}, 79, 251, OptionsWindow::Item::ReadMe},    // io061
    {{17, 192, 36, 36}, {55, 192, 134, 36}, 48, 129, OptionsWindow::Item::Load},      // io030
    {{17, 232, 36, 36}, {55, 232, 134, 36}, 47, 128, OptionsWindow::Item::Save},      // io029
};
constexpr SDL_FRect kMenuEffects{17, 280, 36, 40}, kMenuMusic{58, 280, 36, 40};  // io096/097, io098/099
constexpr SDL_FRect kMenuMidi{99, 280, 128, 20}, kMenuCd{99, 300, 128, 20};
constexpr SDL_FRect kMenuMainMenu{39, 385, 168, 24};
// Volume rows: the label, left arrow (io020), bar, right arrow (io021).
constexpr float kVolumeY[2] = {330, 352};  // music (223), effects (221)
SDL_FRect menuAt(SDL_FRect f, SDL_FRect r) { return {f.x + r.x, f.y + r.y, r.w, r.h}; }
// The port's own, under the game's: autosave, full screen, quit.
constexpr SDL_FRect kMenuFullscreen{17, 430, 104, 20}, kMenuQuit{123, 430, 104, 20};
constexpr int kMenuRed = 2;
void centredText(Ui& ui, SDL_FRect r, const std::string& t, Ui::FontSize size = Ui::FontSize::Small, int color = Ui::kTextYellow) {
    ui.text(r.x + (r.w - ui.textWidth(t, size)) / 2, r.y + (r.h - (size == Ui::FontSize::Small ? 9.0f : 11.0f)) / 2, t, size, color);
}
}  // namespace

void OptionsWindow::draw(Ui& ui, const TextArchive* texts, float sw, float sh) {
    if (!open_) return;
    const SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, 155), this);
    // A settler (io012) over the game's name, edition, copyright and version
    // (texts 0..3) in the window font, the version in grey (colour 98).
    ui.ioIcon(30, menuAt(f, {12, 30, 222, 16}));
    for (int i = 0; i < 4; ++i)
        centredText(ui, menuAt(f, {12, 46.0f + 12.0f * static_cast<float>(i), 222, 16}), gameText(texts, static_cast<std::size_t>(i)), Ui::FontSize::Normal,
                    i == 3 ? 98 : Ui::kTextYellow);
    for (const MenuRow& r : kMenuRows) {
        ui.button(menuAt(f, r.button), kBackOptions);
        ui.ioIcon(r.icon, menuAt(f, r.button));
        ui.tip(menuAt(f, r.button), gameText(texts, static_cast<std::size_t>(r.text)));
        centredText(ui, menuAt(f, r.label), gameText(texts, static_cast<std::size_t>(r.text)), Ui::FontSize::Normal);
    }
    ui.button(menuAt(f, kMenuEffects), kBackOptions);
    ui.ioIcon(effects_ ? 114 : 115, menuAt(f, kMenuEffects));
    ui.tip(menuAt(f, kMenuEffects), gameText(texts, 220));
    ui.button(menuAt(f, kMenuMusic), kBackOptions);
    ui.ioIcon(music_ ? 116 : 117, menuAt(f, kMenuMusic));
    ui.tip(menuAt(f, kMenuMusic), gameText(texts, 222));
    ui.button(menuAt(f, kMenuMidi), kBackOptions);
    centredText(ui, menuAt(f, kMenuMidi), gameText(texts, 188), Ui::FontSize::Normal);
    ui.button(menuAt(f, kMenuCd), kBackOptions);
    centredText(ui, menuAt(f, kMenuCd), gameText(texts, 181), Ui::FontSize::Normal);
    for (int k = 0; k < 2; ++k) {
        const float y = kVolumeY[k];
        const int v = k == 0 ? musicVolume_ : effectsVolume_;
        centredText(ui, menuAt(f, {17, y, 120, 20}), gameText(texts, k == 0 ? 223 : 221), Ui::FontSize::Normal);
        ui.button(menuAt(f, {137, y, 20, 20}), kBackOptions);
        ui.ioIcon(38, menuAt(f, {137, y, 20, 20}));
        const SDL_FRect bar = menuAt(f, {157, y, 50, 20});
        ui.button(bar, 0, true);
        const float w = (bar.w - 6) * static_cast<float>(std::clamp(v, 0, 100)) / 100.0f;
        if (w >= 1) ui.fill({bar.x + 3, bar.y + 3, w, bar.h - 6}, v < 15 ? 0x89 : v < 50 ? 5 : 45);
        ui.button(menuAt(f, {207, y, 20, 20}), kBackOptions);
        ui.ioIcon(39, menuAt(f, {207, y, 20, 20}));
    }
    ui.button(menuAt(f, kMenuMainMenu), kMenuRed);
    centredText(ui, menuAt(f, kMenuMainMenu), gameText(texts, 211), Ui::FontSize::Normal);
    // The port's own: full screen (252) and quit (125).
    if (!portRow_) return;
    ui.button(menuAt(f, kMenuFullscreen), kBackOptions, fullscreen_);
    centredText(ui, menuAt(f, kMenuFullscreen), gameText(texts, 252));
    ui.button(menuAt(f, kMenuQuit), kMenuRed);
    centredText(ui, menuAt(f, kMenuQuit), gameText(texts, 125));
}

std::optional<OptionsWindow::Item> OptionsWindow::click(float x, float y, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return std::nullopt;
    const SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (!*inside) return std::nullopt;
    if (closeHit(f, x, y)) {
        close();
        return std::nullopt;
    }
    for (const MenuRow& r : kMenuRows)
        if (hit(menuAt(f, r.button), x, y) || hit(menuAt(f, r.label), x, y)) return r.item;
    if (hit(menuAt(f, kMenuEffects), x, y)) return Item::Effects;
    if (hit(menuAt(f, kMenuMusic), x, y)) return Item::Music;
    if (hit(menuAt(f, kMenuMidi), x, y)) return Item::MidiPlayer;
    if (hit(menuAt(f, kMenuCd), x, y)) return Item::CdPlayer;
    for (int k = 0; k < 2; ++k)
        for (int side = 0; side < 2; ++side)
            if (hit(menuAt(f, {side ? 207.0f : 137.0f, kVolumeY[k], 20, 20}), x, y)) {
                const int v = k == 0 ? musicVolume_ : effectsVolume_;
                clickedVolume_ = std::clamp(v + (side ? 10 : -10), 0, 100);
                return k == 0 ? Item::MusicVolume : Item::EffectsVolume;
            }
    if (hit(menuAt(f, kMenuMainMenu), x, y)) return Item::MainMenu;
    if (portRow_ && hit(menuAt(f, kMenuFullscreen), x, y)) return Item::Fullscreen;
    if (portRow_ && hit(menuAt(f, kMenuQuit), x, y)) return Item::Quit;
    return std::nullopt;
}

SDL_FRect AttackWindow::button(SDL_FRect f, int i) {
    const float x0 = f.x + Ui::kSideWidth + 6, y0 = f.y + Ui::kTitleHeight + 30, w = kW - 2 * Ui::kSideWidth - 12;
    switch (i) {
        case 0: return {x0, y0, 36, 26};
        case 1: return {x0 + w - 36, y0, 36, 26};
        case 2: return {x0, y0 + 32, w / 2 - 2, 24};
        case 3: return {x0 + w / 2 + 2, y0 + 32, w / 2 - 2, 24};
        default: return {x0, y0 + 62, w, 26};
    }
}

// Texts (ONGAME.ENG): 236 attack, 265 no attack possible, 266 number of
// attackers, 267/268 strong/weak attackers, 271 to the attack.
void AttackWindow::draw(Ui& ui, const Game& game, int viewer, const TextArchive* texts, float sw, float sh) {
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, 236), this);
    const int available = game.attackersAvailable(viewer, target_);
    count_ = std::clamp(count_, available > 0 ? 1 : 0, available);
    const float x0 = f.x + Ui::kSideWidth + 6, y0 = f.y + Ui::kTitleHeight + 6;
    if (available == 0) {
        ui.text(x0, y0 + 40, gameText(texts, 265));
        return;
    }
    ui.text(x0, y0 + 4, gameText(texts, 266));
    for (int i = 0; i < 5; ++i) {
        SDL_FRect r = button(f, i);
        const bool on = (i == 2 && strong_) || (i == 3 && !strong_);
        ui.button(r, i < 2 || i == 4 || on ? kBackGreen : kBackStone, on);
        std::string label = i == 0 ? "-" : i == 1 ? "+" : gameText(texts, static_cast<std::size_t>(i == 2 ? 267 : i == 3 ? 268 : 271));
        const auto fs = i < 2 ? Ui::FontSize::Large : Ui::FontSize::Small;
        ui.text(r.x + (r.w - ui.textWidth(label, fs)) / 2, r.y + (i < 2 ? 5 : 8), label, fs);
    }
    const std::string n = std::to_string(count_) + " / " + std::to_string(available);
    SDL_FRect l = button(f, 0);
    ui.text(f.x + (f.w - ui.textWidth(n)) / 2, l.y + 6, n);
}

std::optional<cmd::Attack> AttackWindow::click(float x, float y, const Game& game, int viewer, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return std::nullopt;
    SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (!*inside) return std::nullopt;
    if (closeHit(f, x, y)) {
        close();
        return std::nullopt;
    }
    const int available = game.attackersAvailable(viewer, target_);
    if (hit(button(f, 0), x, y)) count_ = std::max(1, count_ - 1);
    else if (hit(button(f, 1), x, y)) count_ = std::min(available, count_ + 1);
    else if (hit(button(f, 2), x, y)) strong_ = true;
    else if (hit(button(f, 3), x, y)) strong_ = false;
    else if (hit(button(f, 4), x, y) && available > 0) {
        close();
        cmd::Attack a{viewer, target_, std::min(count_, available)};
        a.strong = strong_;
        return a;
    }
    return std::nullopt;
}

// Texts (ONGAME.ENG): 561 game over, 564 the winner, 349 "player %ld",
// 562 go on playing, 563 end the game.
// The game over: "Winner" (564) or "Winners" (565) with the portraits of
// the winner and its allies (36 x 48 each, side by side in the middle, a
// strip of the player's colour under each), then Continue and End (red).
void GameOverWindow::draw(Ui& ui, const Game& game, const std::array<int, 7>& leaders, const TextArchive* texts, float sw, float sh) {
    if (!open_) return;
    const SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, 561), this);
    ui.stripes(f);
    auto centred = [&](float y, const std::string& t) { ui.text(f.x + (f.w - ui.textWidth(t)) / 2, y, t); };
    if (message_ >= 0) {
        centred(f.y + 44, gameText(texts, static_cast<std::size_t>(message_)));
    } else if (winner_ >= 0) {
        // Each leader's portrait (IO.DAT cast_18..30, the game's leader table).
        static constexpr int kPortrait[12] = {30, 18, 19, 28, 23, 22, 21, 20, 27, 25, 29, 24};
        std::vector<int> winners;
        for (const auto& hq : game.headquarters())
            if (hq.player >= 0 && hq.player < 7 && (hq.player == winner_ || game.friends(winner_, hq.player)) &&
                std::find(winners.begin(), winners.end(), hq.player) == winners.end())
                winners.push_back(hq.player);
        std::sort(winners.begin(), winners.end());
        centred(f.y + 44, gameText(texts, winners.size() > 1 ? 565 : 564));
        float x = f.x + (kW - 36.0f * static_cast<float>(winners.size())) / 2;
        for (int p : winners) {
            const int l = leaders[static_cast<std::size_t>(p)];
            if (l >= 0 && l < 12) ui.ioIcon(233 + kPortrait[l], {x, f.y + 70, 36, 48});
            ui.fill({x, f.y + 118, 36, 8}, 129 + 4 * p);
            x += 36;
        }
    }
    for (int i = 0; i < 2; ++i) {
        const SDL_FRect r = button(f, i);
        ui.button(r, i == 0 ? kBackGreen : 2);
        const std::string label = gameText(texts, i == 0 ? 562 : 563);
        ui.text(r.x + (r.w - ui.textWidth(label)) / 2, r.y + 5, label);
    }
}

std::optional<GameOverWindow::Item> GameOverWindow::click(float x, float y, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return std::nullopt;
    SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    for (int i = 0; i < 2; ++i)
        if (hit(button(f, i), x, y)) {
            close();
            return static_cast<Item>(i);
        }
    return std::nullopt;
}

// Titles (ONGAME.ENG): 194 "Save game?", 195 "Load game?"; an empty slot is
// 316 (a button when saving, plain text when loading); 217 cancel; when
// saving, 555 "Automatic save" and its choices 556..560 (the current one
// pressed).
void SaveLoadWindow::draw(Ui& ui, const TextArchive* texts, float sw, float sh) {
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, saving_ ? 194 : 195), this);
    auto centred = [&](SDL_FRect r, const std::string& t) { ui.text(r.x + (r.w - ui.textWidth(t)) / 2, r.y + (r.h - 11) / 2 + 1, t); };
    for (int i = 0; i < static_cast<int>(slots_.size()); ++i) {
        const Slot& s = slots_[static_cast<std::size_t>(i)];
        const SDL_FRect r = slotRow(f, i);
        std::string label = (s.name.empty() ? "" : s.name + " ") + (s.used ? s.label : gameText(texts, 316));
        if (saving_ || s.used) ui.button(r, kBackStone);
        // Too long for its row (the autosave's name and the game's): the small font,
        // and if that is too long still, "Auto:" for the autosave's name.
        if (ui.textWidth(label) > r.w - 6) {
            if (ui.textWidth(label, Ui::FontSize::Small) > r.w - 6 && !s.name.empty()) label = "Auto: " + s.label;
            ui.text(r.x + (r.w - ui.textWidth(label, Ui::FontSize::Small)) / 2, r.y + (r.h - 9) / 2 + 1, label, Ui::FontSize::Small);
        } else {
            centred(r, label);
        }
        if (shares(i)) {
            ui.button(shareButton(f, i), kBackStone);
            ui.ioIconFit(59, shareButton(f, i));  // the post's pigeon
        }
    }
    ui.button(cancel(f), kBackStone);
    centred(cancel(f), gameText(texts, 217));
    if (!saving_) return;
    centred({f.x + 25, f.y + 280, 200, 20}, gameText(texts, 555));
    for (int k = 0; k < 5; ++k) {
        ui.button(autosaveButton(f, k), kBackStone, k == autosave_);
        centred(autosaveButton(f, k), gameText(texts, static_cast<std::size_t>(556 + k)));
    }
}

std::optional<int> SaveLoadWindow::click(float x, float y, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return std::nullopt;
    SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (!*inside) return std::nullopt;
    if (closeHit(f, x, y) || hit(cancel(f), x, y)) {
        close();
        return std::nullopt;
    }
    for (int i = 0; i < static_cast<int>(slots_.size()); ++i)
        if (shares(i) && hit(shareButton(f, i), x, y)) {
            lastShare_ = shareButton(f, i);
            return kShare + i;
        }
    for (int i = 0; i < static_cast<int>(slots_.size()); ++i)
        if (hit(slotRow(f, i), x, y) && (saving_ || slots_[static_cast<std::size_t>(i)].used)) {
            close();
            return i;
        }
    if (saving_)
        for (int k = 0; k < 5; ++k)
            if (hit(autosaveButton(f, k), x, y)) {
                autosave_ = k;
                return kAutosave + k;
            }
    return std::nullopt;
}

namespace {
// The register's buttons (window coordinates, the game's): help, first,
// previous, next, last, go to, and the ship's own (target harbour / stop).
constexpr SDL_FRect kShipButtons[7] = {{18, 238 - 48, 30, 32}, {55, 194, 28, 24},  {83, 194, 28, 24}, {111, 194, 28, 24},
                                       {139, 194, 28, 24},     {171, 194, 28, 24}, {199, 194, 28, 24}};
// The ways (0 north, then clockwise: the expedition's sectors), 18 x 18 around
// the colony button at (60, 81): IO picture, tooltip.
constexpr struct {
    float x, y;
    int icon, tip;
} kWays[6] = {{60, 61, 185, 536}, {80, 70, 186, 538}, {80, 90, 181, 539}, {60, 100, 182, 541}, {40, 90, 183, 540}, {40, 70, 184, 537}};
constexpr SDL_FRect kColony{60, 81, 18, 18};
SDL_FRect inWindow(SDL_FRect f, SDL_FRect r) { return {f.x + r.x, f.y + r.y, r.w, r.h}; }
// An expedition ship waiting for orders.
bool waiting(const Ship& s) { return s.mode == Ship::Mode::Expedition && !s.sailing; }
}  // namespace

std::vector<int> ShipListWindow::shipsOf(const Game& game, int viewer) {
    std::vector<int> out;
    for (std::size_t i = 0; i < game.ships().size(); ++i)
        if (game.ships()[i].used && game.ships()[i].player == viewer) out.push_back(static_cast<int>(i));
    return out;
}

int ShipListWindow::current(const Game& game, int viewer) {
    const std::vector<int> v = shipsOf(game, viewer);
    if (v.empty()) return -1;
    for (std::size_t i = 0; i < v.size(); ++i)
        if (v[i] == ship_) return static_cast<int>(i);
    ship_ = v.front();
    return 0;
}

// Texts (ONGAME.ENG): 187 the title, 528..531 first .. last ship, 532 go to the
// ship, 533 no ships, 534 target harbour, 552 stop the expedition, 536..541
// the ways, 542 found a colony. IO.DAT 228 the parchment (iobob_00), 102..105
// first .. last, 107 go to, 178 target harbour, 213 stop, 181..186 the ways,
// 187 found a colony. The name: NAMES.ENG 200 + the ship's record (past the
// 39 names the first one with a number), in colour 26.
void ShipListWindow::draw(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* texts, const TextArchive* names, float sw, float sh) {
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, 187), this);
    const float px = f.x + 11, py = f.y + 21;
    ui.ioIcon(228, {px, py, 230, 162});
    ui.helpButtonAt(inWindow(f, kShipButtons[0]), 1004);
    static constexpr int kIcons[5] = {102, 103, 104, 105, 107};
    static constexpr int kTips[5] = {528, 529, 530, 531, 532};
    for (int i = 0; i < 5; ++i) {
        const SDL_FRect r = inWindow(f, kShipButtons[i + 1]);
        ui.button(r, kBackGreen);
        ui.ioIcon(kIcons[i], r);
        ui.tip(r, gameText(texts, static_cast<std::size_t>(kTips[i])));
    }
    const std::vector<int> ships = shipsOf(game, viewer);
    const int k = current(game, viewer);
    constexpr int kInk = 26;
    if (k < 0) {
        const std::string t = gameText(texts, 533);
        ui.text(px + (230 - ui.textWidth(t)) / 2, py + 81 - 5, t, Ui::FontSize::Normal, kInk);
        return;
    }
    const Ship& s = game.ships()[static_cast<std::size_t>(ship_)];
    // Named by its record: the first ship Neptun, ...; from the 40th the first name with a number.
    std::string name = gameText(names, static_cast<std::size_t>(ship_ < 39 ? 200 + ship_ : 200));
    if (ship_ >= 39) name += " " + std::to_string(ship_ - 37);
    ui.text(px + 30, py + 21, name, Ui::FontSize::Normal, kInk);
    ui.text(px + 180, py + 21, std::to_string(k + 1) + "/" + std::to_string(ships.size()), Ui::FontSize::Normal, kInk);
    if (shipSprites_) ui.sprite(*shipSprites_, 12, px + 126, py + 97, 128 + 4 * (viewer % 7), ui.mapPalette());
    // The cargo: wares 10 apart, 16 to a row, then the people.
    int slot = 0;
    for (int w = 0; w < kWareTypes; ++w)
        for (int j = 0; j < s.wares[static_cast<std::size_t>(w)]; ++j, ++slot)
            ui.mapSprite(2200 + wareGraphic(w), px + 40 + 10 * static_cast<float>(slot % 16), py + 108 + 14 * static_cast<float>(slot / 16));
    static constexpr int kPeopleOrder[kJobTypes] = {0,  19, 20, 1,  3,  5,  2,  6,  4,  7,  13, 14, 8,  9,  10,
                                                    12, 11, 15, 18, 16, 17, 28, 21, 27, 29, 22, 23, 24, 25, 26};
    for (int job : kPeopleOrder)
        for (int j = 0; j < s.people[static_cast<std::size_t>(job)]; ++j, ++slot) {
            const float x = px + 50 + 10 * static_cast<float>(slot % 16), y = py + 115 + 14 * static_cast<float>(slot / 16);
            if (job == 29) ui.mapSprite(2016, x, y);  // a donkey
            else ui.figure(nation, job, viewer, x, y);
        }
    // The ship's own button.
    const SDL_FRect own = inWindow(f, kShipButtons[6]);
    if (s.mode == Ship::Mode::Trade) {
        ui.button(own, kBackGreen);
        ui.ioIcon(178, own);
        ui.tip(own, gameText(texts, 534));
    } else if (s.mode == Ship::Mode::Expedition) {
        ui.button(own, kBackGreen);
        ui.ioIcon(213, own);
        ui.tip(own, gameText(texts, 552));
    }
    if (!waiting(s)) return;
    if (s.canFound) {
        const SDL_FRect r = inWindow(f, kColony);
        ui.button(r, kBackGreen);
        ui.ioIcon(187, r);
        ui.tip(r, gameText(texts, 542));
    }
    for (int d = 0; d < 6; ++d) {
        if (!s.sectors[static_cast<std::size_t>(d)]) continue;
        const SDL_FRect r = inWindow(f, {kWays[d].x, kWays[d].y, 18, 18});
        ui.button(r, kBackGreen);
        ui.ioIcon(kWays[d].icon, r);
        ui.tip(r, gameText(texts, static_cast<std::size_t>(kWays[d].tip)));
    }
}

std::optional<ShipListWindow::Result> ShipListWindow::click(float x, float y, const Game& game, int viewer, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return std::nullopt;
    SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (!*inside) return std::nullopt;
    if (closeHit(f, x, y)) {
        close();
        return std::nullopt;
    }
    const std::vector<int> ships = shipsOf(game, viewer);
    const int k = current(game, viewer);
    if (k < 0) return std::nullopt;
    const int last = static_cast<int>(ships.size()) - 1;
    auto show = [&](int i) { ship_ = ships[static_cast<std::size_t>(std::clamp(i, 0, last))]; };
    const Ship& s = game.ships()[static_cast<std::size_t>(ship_)];
    if (hit(inWindow(f, kShipButtons[1]), x, y)) show(0);
    else if (hit(inWindow(f, kShipButtons[2]), x, y)) show(k - 1);
    else if (hit(inWindow(f, kShipButtons[3]), x, y)) show(k + 1);
    else if (hit(inWindow(f, kShipButtons[4]), x, y)) show(last);
    else if (hit(inWindow(f, kShipButtons[5]), x, y)) return Result{s.pos, std::nullopt};
    else if (hit(inWindow(f, kShipButtons[6]), x, y)) {
        if (s.mode == Ship::Mode::Trade && s.harbour < game.harbours().size() && game.harbours()[s.harbour].used) {
            const Building& h = game.buildings()[game.harbours()[s.harbour].building];
            return Result{NodePos{h.pos[0], h.pos[1]}, std::nullopt};
        }
        if (s.mode == Ship::Mode::Expedition) return Result{std::nullopt, cmd::ShipCommand{viewer, ship_, cmd::ShipCommand::kCancel}};
    } else if (waiting(s)) {
        if (s.canFound && hit(inWindow(f, kColony), x, y)) return Result{std::nullopt, cmd::ShipCommand{viewer, ship_, cmd::ShipCommand::kFound}};
        for (int d = 0; d < 6; ++d)
            if (s.sectors[static_cast<std::size_t>(d)] && hit(inWindow(f, {kWays[d].x, kWays[d].y, 18, 18}), x, y))
                return Result{std::nullopt, cmd::ShipCommand{viewer, ship_, d}};
    }
    return std::nullopt;
}

// The texts of the game's letter kinds (ONGAME.ENG).
std::string PostWindow::text(const Letter& l, const TextArchive* texts, const TextArchive* names) {
    using N = Game::Notice;
    switch (l.notice.kind) {
        case N::GeologistFound: {
            // 463 "found: %s", the resource 464 iron, 465 gold, 466 coal, 467 granite, 468 water.
            std::string t = gameText(texts, 463), what = gameText(texts, static_cast<std::size_t>(464 + std::clamp(l.notice.ship, 0, 4)));
            if (auto at = t.find("%s"); at != std::string::npos) t.replace(at, 2, what);
            return t;
        }
        case N::NewBuildingType: return gameText(texts, 477) + "@" + gameText(names, static_cast<std::size_t>(50 + std::max(0, l.notice.buildingType)));
        case N::MilitaryOccupied: return gameText(texts, 462);
        case N::UnderAttack: return gameText(texts, 470);
        case N::BuildingLost: return gameText(texts, 487);
        case N::BuildingTaken: return gameText(texts, 486);
        case N::LandLost: return gameText(texts, 494);
        case N::Bombarded: return gameText(texts, 495);
        default: break;
    }
    const int k = static_cast<int>(l.notice.kind);
    // 10..14: 480.. (storehouse, mine, well, ship site, ship); 17..21: 488.. (fish, stone, expedition ready / landed, lookout tower).
    if (k == 2) return gameText(texts, 470);  // also an attack
    if (k == 4 || k == 5) return gameText(texts, static_cast<std::size_t>(469 + k));  // not saved for 30 / 60 minutes
    if (k == 8 || k == 9) return gameText(texts, static_cast<std::size_t>(470 + k));  // the emergency programme on / off
    if (k >= 10 && k <= 14) return gameText(texts, static_cast<std::size_t>(470 + k));
    if (k >= 17 && k <= 21) return gameText(texts, static_cast<std::size_t>(471 + k));
    return {};
}

// The category of a letter kind (the game's table): 0 military, 1 the
// geologists', 2 economy, 3 various (each has its own list and filter).
int letterCategory(int kind) {
    static constexpr std::array<u8, 25> kCategory = {0, 1, 0, 2, 3, 3, 3, 3, 2, 2, 3, 3, 3, 3, 3, 0, 0, 3, 3, 3, 3, 0, 0, 0, 0};
    return kind >= 0 && kind < 25 ? kCategory[static_cast<std::size_t>(kind)] : 3;
}

bool PostWindow::shown(const Letter& l) const {
    const int c = letterCategory(static_cast<int>(l.notice.kind));
    return filter_ < 0 || filter_ == c;
}

std::vector<int> PostWindow::visible() const {
    std::vector<int> v;
    for (std::size_t i = 0; i < letters_.size(); ++i)
        if (shown(letters_[i])) v.push_back(static_cast<int>(i));
    return v;
}

bool PostWindow::add(const Game::Notice& n, std::uint64_t tick) {
    // One letter per attacked place while it is there (the game's rule).
    if (n.kind == Game::Notice::UnderAttack)
        for (const Letter& l : letters_)
            if (l.notice.kind == n.kind && l.notice.pos == n.pos) return false;
    if (letters_.size() >= 20) letters_.erase(letters_.begin());
    letters_.push_back({n, tick});
    unread_ = true;
    if (open_) at_ = static_cast<int>(visible().size()) - 1;
    return true;
}

namespace {
// The post office's buttons (from the window's top-left): the filters (all,
// then military, geologists', economy, various), the mission, first ..
// last, and right to left delete, go to, to save.
constexpr SDL_FRect kPostFilter[5] = {{15, 25, 36, 36}, {55, 25, 36, 36}, {91, 25, 36, 36}, {127, 25, 36, 36}, {163, 25, 36, 36}};
constexpr SDL_FRect kPostMission{199, 25, 36, 36};
constexpr SDL_FRect kPostHelp{18, 236, 30, 32};
constexpr SDL_FRect kPostDelete{213, 240, 24, 24}, kPostGoTo{189, 240, 24, 24}, kPostSave{165, 240, 24, 24};
SDL_FRect postNav(int i) { return {50.0f + 29.0f * static_cast<float>(i), 240, 28, 24}; }
SDL_FRect in(SDL_FRect f, SDL_FRect r) { return {f.x + r.x, f.y + r.y, r.w, r.h}; }
// IO icons (ioNNN = IO.DAT NNN + 18): io172 all, io012 swords, io002
// geologist, io010 economy, io171 various; io061 mission; io084..087 first ..
// last; io088 delete, io089 go to, io156 to save.
constexpr int kPostFilterIcon[5] = {190, 30, 20, 28, 189};
constexpr int kPostMissionIcon = 79, kPostDeleteIcon = 106, kPostGoToIcon = 107, kPostSaveIcon = 174;
// Letters about a place (all but the save reminders, a new building type and
// the emergency programme): "go to" is there.
bool placeLetter(const PostWindow::Letter& l) {
    using N = Game::Notice;
    const auto k = l.notice.kind;
    return k != N::NotSaved30 && k != N::NotSaved60 && k != N::NewBuildingType && k != N::EmergencyOn && k != N::EmergencyOff;
}
bool savingLetter(const PostWindow::Letter& l) {
    return l.notice.kind == Game::Notice::NotSaved30 || l.notice.kind == Game::Notice::NotSaved60;
}
}  // namespace

void PostWindow::draw(Ui& ui, const TextArchive* texts, const TextArchive* names, int nation, bool mission, float sw, float sh) {
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, 179), this);
    ui.helpButtonAt(in(f, kPostHelp), 1007);  // the game's help ("Information", 504)
    for (int i = 0; i < 5; ++i) {
        const SDL_FRect r = in(f, kPostFilter[i]);
        ui.button(r, kBackGreen, filter_ == i - 1);
        ui.ioIcon(kPostFilterIcon[i], r);
        ui.tip(r, gameText(texts, static_cast<std::size_t>(450 + i)));
    }
    if (mission) {
        const SDL_FRect r = in(f, kPostMission);
        ui.button(r, kBackGreen);
        ui.ioIcon(kPostMissionIcon, r);
        ui.tip(r, gameText(texts, 493));
    }
    for (int i = 0; i < 4; ++i) {
        ui.button(in(f, postNav(i)), kBackGreen);
        ui.ioIcon(102 + i, in(f, postNav(i)));
        ui.tip(in(f, postNav(i)), gameText(texts, static_cast<std::size_t>(456 + i)));
    }
    // The letter, in its area (11, 69) 230 x 162.
    const float x0 = f.x + 15;
    float y = f.y + 72;
    const std::vector<int> v = visible();
    if (v.empty()) {
        ui.text(x0, y + 40, gameText(texts, 469));
        return;
    }
    at_ = std::clamp(at_, 0, static_cast<int>(v.size()) - 1);
    const Letter& l = letters_[static_cast<std::size_t>(v[static_cast<std::size_t>(at_)])];
    // "List: %ld/%ld - Czas: %ld:%2.2ld:%2.2ld" with the game time (about 8 steps a second).
    const long seconds = static_cast<long>(l.tick / 8);
    char head[160];
    std::snprintf(head, sizeof head, gameText(texts, 476).c_str(), static_cast<long>(at_ + 1), static_cast<long>(v.size()), seconds / 3600,
                  seconds / 60 % 60, seconds % 60);
    ui.text(x0, y, head, Ui::FontSize::Small);
    y += 20;
    if (l.notice.buildingType >= 0 && l.notice.buildingType < kBuildingTypes)
        ui.buildingIcon(nation, buildingType(l.notice.buildingType).gfx(), {f.x + 11 + 230 / 2 - 29, f.y + 69 + 162 - 50, 58, 44});
    std::string t = text(l, texts, names);
    std::size_t start = 0;
    while (start <= t.size()) {
        const std::size_t at = t.find('@', start);
        ui.text(x0, y, t.substr(start, at == std::string::npos ? std::string::npos : at - start));
        y += 16;
        if (at == std::string::npos) break;
        start = at + 1;
    }
    auto extra = [&](SDL_FRect r, int icon, int tip) {
        ui.button(in(f, r), kBackGreen);
        ui.ioIcon(icon, in(f, r));
        ui.tip(in(f, r), gameText(texts, static_cast<std::size_t>(tip)));
    };
    extra(kPostDelete, kPostDeleteIcon, 461);
    if (placeLetter(l)) extra(kPostGoTo, kPostGoToIcon, 460);
    if (savingLetter(l)) extra(kPostSave, kPostSaveIcon, 485);
}

std::optional<PostWindow::Action> PostWindow::click(float x, float y, bool mission, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return std::nullopt;
    SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (!*inside) return std::nullopt;
    if (closeHit(f, x, y)) {
        close();
        return std::nullopt;
    }
    for (int i = 0; i < 5; ++i)
        if (hit(in(f, kPostFilter[i]), x, y)) {
            filter_ = i - 1;
            at_ = static_cast<int>(visible().size()) - 1;
            return std::nullopt;
        }
    if (mission && hit(in(f, kPostMission), x, y)) return Action{Action::Kind::Mission};
    for (int i = 0; i < 4; ++i)
        if (hit(in(f, postNav(i)), x, y)) {
            press(i);
            return std::nullopt;
        }
    const std::vector<int> v = visible();
    if (v.empty()) return std::nullopt;
    const Letter& l = letters_[static_cast<std::size_t>(v[static_cast<std::size_t>(std::clamp(at_, 0, static_cast<int>(v.size()) - 1))])];
    if (hit(in(f, kPostDelete), x, y)) {
        press(5);
        return std::nullopt;
    }
    if (placeLetter(l) && hit(in(f, kPostGoTo), x, y)) {
        if (auto p = press(4)) return Action{Action::Kind::GoTo, *p};
        return std::nullopt;
    }
    if (savingLetter(l) && hit(in(f, kPostSave), x, y)) {
        close();
        return Action{Action::Kind::Save};
    }
    return std::nullopt;
}

std::optional<NodePos> PostWindow::press(int b) {
    const std::vector<int> v = visible();
    if (!open_ || v.empty()) return std::nullopt;
    const int last = static_cast<int>(v.size()) - 1;
    at_ = std::clamp(at_, 0, last);
    switch (b) {
        case 0: at_ = 0; break;
        case 1: at_ = std::max(0, at_ - 1); break;
        case 2: at_ = std::min(last, at_ + 1); break;
        case 3: at_ = last; break;
        case 4: return letters_[static_cast<std::size_t>(v[static_cast<std::size_t>(at_)])].notice.pos;
        case 5:
            letters_.erase(letters_.begin() + v[static_cast<std::size_t>(at_)]);
            at_ = std::min(at_, static_cast<int>(visible().size()) - 1);
            break;
        default: break;
    }
    return std::nullopt;
}

void TextFileWindow::open(std::string title, const Bytes& file) {
    open_ = true, title_ = std::move(title), top_ = 0;
    w_ = kW, h_ = kH, wrap_ = false;
    lines_.assign(1, std::string());
    for (u8 c : file) {
        if (c == '\r' || c == 0x1A) continue;  // carriage returns, the DOS end-of-file mark
        if (c == '\n') lines_.emplace_back();
        else if (c == '\t') lines_.back() += "    ";
        else lines_.back() += static_cast<char>(c);
    }
    while (!lines_.empty() && lines_.back().empty()) lines_.pop_back();
}

void TextFileWindow::openHelp(std::string title, const Bytes& file, float width) {
    open(std::move(title), file);
    w_ = width, h_ = kH, wrap_ = true;
}

void TextFileWindow::scrollBy(int lines) {
    top_ = std::clamp(top_ + lines, 0, std::max(0, static_cast<int>(lines_.size()) - rows()));
}

bool TextFileWindow::scroll(int lines, float x, float y, float sw, float sh) {
    if (!open_ || !hit(frame(sw, sh), x, y)) return false;
    scrollBy(lines);
    return true;
}

void TextFileWindow::draw(Ui& ui, float sw, float sh) {
    if (!open_) return;
    if (wrap_) {
        // Words wrapped to the width, the window as high as the text.
        const float width = w_ - 2 * Ui::kSideWidth - 12;
        std::vector<std::string> out;
        for (const std::string& l : lines_) {
            std::string line, word;
            auto flush = [&] {
                if (word.empty()) return;
                const std::string c = line.empty() ? word : line + " " + word;
                if (!line.empty() && ui.textWidth(c) > width) out.push_back(line), line = word;
                else line = c;
                word.clear();
            };
            for (char ch : l) {
                if (ch == ' ') flush();
                else word += ch;
            }
            flush();
            out.push_back(line);
        }
        lines_ = std::move(out);
        h_ = std::min(kH, Ui::kTitleHeight + Ui::kBottomHeight + 12 + kLine * static_cast<float>(lines_.size()));
        wrap_ = false;
    }
    const SDL_FRect f = frame(sw, sh);
    ui.window(f, title_, this);
    const float x = f.x + Ui::kSideWidth + 6, y0 = f.y + Ui::kTitleHeight + 4;
    for (int r = 0; r < rows() && top_ + r < static_cast<int>(lines_.size()); ++r)
        ui.text(x, y0 + static_cast<float>(r) * kLine, lines_[static_cast<std::size_t>(top_ + r)]);
    // How far down: a mark on the right edge.
    const int n = static_cast<int>(lines_.size());
    if (n > rows()) {
        const float h = f.h - Ui::kTitleHeight - Ui::kBottomHeight - 8;
        const float at = y0 + h * static_cast<float>(top_) / static_cast<float>(n);
        ui.fill({f.x + f.w - Ui::kSideWidth - 5, at, 3, std::max(6.0f, h * static_cast<float>(rows()) / static_cast<float>(n))}, Ui::kTextYellow);
    }
}

void TextFileWindow::click(float x, float y, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return;
    const SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (*inside && closeHit(f, x, y)) close();
    // A click in the upper or lower half turns a page.
    else if (*inside && y > f.y + Ui::kTitleHeight) page(y < f.y + f.h / 2 ? -1 : 1);
}

float MusicWindow::height() const {
    if (!cd_) return 152;
    const float rows = static_cast<float>((tracks_.size() + 4) / 5);
    return 30 * rows + 62 + (tracks_.empty() ? 0 : 84);
}

SDL_FRect MusicWindow::modeButton(SDL_FRect f, int i) const {
    if (!cd_) return {f.x + 31, f.y + f.h - 35, 160, 20};  // the MIDI player: stop only
    static constexpr float kAt[4] = {0, 20, 48, 76};
    return {f.x + 31, f.y + f.h - 112 + kAt[i], 160, 20};
}

void MusicWindow::draw(Ui& ui, const TextArchive* texts, float sw, float sh) {
    if (!open_) return;
    const SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, cd_ ? 181 : 188), this);
    for (std::size_t i = 0; i < count(); ++i) {
        const SDL_FRect r = entry(f, i);
        const bool on = static_cast<int>(i) == playing_;
        ui.button(r, on ? kBackGreen : kBackStone, on);
        const std::string label = std::to_string(cd_ ? tracks_[i] : static_cast<int>(i) + 1);
        ui.text(r.x + (r.w - ui.textWidth(label)) / 2, r.y + 8, label);
    }
    auto labelled = [&](SDL_FRect r, int text, bool on) {
        ui.button(r, on ? kBackGreen : kBackStone, on);
        const std::string label = gameText(texts, static_cast<std::size_t>(text));
        // The game's text buttons: the style's font (font11) centred, one pixel lower.
        ui.text(r.x + (r.w - ui.textWidth(label)) / 2, r.y + (r.h - 11) / 2 + 1, label);
    };
    if (cd_ && tracks_.empty()) {
        const std::string t = gameText(texts, 315);
        ui.text(f.x + (f.w - ui.textWidth(t)) / 2, f.y + f.h - 32, t);
        return;
    }
    if (cd_) {
        labelled(modeButton(f, 0), 320, order_ == Order::Single);
        labelled(modeButton(f, 1), 322, order_ == Order::Normal);
        labelled(modeButton(f, 2), 321, order_ == Order::Random);
        labelled(modeButton(f, 3), 314, false);
    } else {
        labelled(modeButton(f, 3), 314, false);
    }
}

std::optional<MusicWindow::Action> MusicWindow::click(float x, float y, float sw, float sh, bool* inside) {
    *inside = false;
    if (!open_) return std::nullopt;
    const SDL_FRect f = frame(sw, sh);
    *inside = hit(f, x, y);
    if (!*inside) return std::nullopt;
    if (closeHit(f, x, y)) {
        close();
        return std::nullopt;
    }
    for (std::size_t i = 0; i < count(); ++i)
        if (hit(entry(f, i), x, y)) return Action{Action::Kind::Play, static_cast<int>(i)};
    if (cd_ && tracks_.empty()) return std::nullopt;
    if (hit(modeButton(f, 3), x, y)) return Action{Action::Kind::Stop};
    if (cd_)
        for (int m = 0; m < 3; ++m)
            if (hit(modeButton(f, m), x, y)) {
                static constexpr Order kOrder[3] = {Order::Single, Order::Normal, Order::Random};
                return Action{Action::Kind::Order, 0, kOrder[m]};
            }
    return std::nullopt;
}

void HelpLineWindow::draw(Ui& ui, const TextArchive* texts, const std::string& text, float sw, float sh) {
    if (!open_) return;
    const SDL_FRect f = frame(sw, sh);
    ui.window(f, gameText(texts, 554), this);
    // The text line from (16, 21), as wide as the window less 32.
    std::string t = text;
    for (char& c : t)
        if (c == '@' || c == '\n') c = ' ';
    ui.text(f.x + 16, f.y + 23, t, Ui::FontSize::Small);
}

void HelpLineWindow::click(float x, float y, float sw, float sh, bool* inside) {
    const SDL_FRect f = frame(sw, sh);
    *inside = open_ && hit(f, x, y);
    if (*inside && closeHit(f, x, y)) close();
}

}  // namespace s2

namespace s2 {

namespace {
// IO icons (ioNNN = IO.DAT NNN + 18): yes, no, save, go to; button backs
// grey 0, red 2, green 6 (the game's button styles 0, 1, 3).
constexpr int kIconYes = 32, kIconNo = 40, kIconSave = 47, kIconGoTo = 107;
constexpr int kConfirmGrey = 0, kConfirmRed = 2, kConfirmGreen = 6;
struct ConfirmButton {
    SDL_FRect r;  // from the window's top-left
    int icon, back, tip;
    ConfirmWindow::Choice choice;
};
constexpr ConfirmButton kDemolishButtons[] = {
    {{14, 140, 66, 40}, kIconYes, kConfirmRed, 216, ConfirmWindow::Choice::DoIt},
    {{82, 140, 66, 40}, kIconNo, kConfirmGrey, 217, ConfirmWindow::Choice::Cancel},
    {{150, 140, 36, 40}, kIconGoTo, kConfirmGrey, 219, ConfirmWindow::Choice::GoTo},
};
constexpr ConfirmButton kEndGameButtons[] = {
    {{16, 24, 70, 56}, kIconYes, kConfirmGreen, 216, ConfirmWindow::Choice::DoIt},
    {{88, 24, 70, 56}, kIconNo, kConfirmRed, 217, ConfirmWindow::Choice::Cancel},
    {{160, 24, 64, 56}, kIconSave, kConfirmGrey, -1, ConfirmWindow::Choice::Save},
};
SDL_FRect at(SDL_FRect f, SDL_FRect r) { return {f.x + r.x, f.y + r.y, r.w, r.h}; }
}  // namespace

void ConfirmWindow::draw(Ui& ui, const Game& game, const std::array<int, 7>& nations, const std::array<const ItemArchive*, 4>& nationSprites,
                         const Palette* palette, const TextArchive* names, const TextArchive* texts, float sw, float sh) {
    if (!open_) return;
    const SDL_FRect f = frame(sw, sh);
    if (!endGame_ && (building_ >= game.buildings().size() || !game.buildings()[building_].used)) {
        open_ = false;  // gone meanwhile
        return;
    }
    ui.window(f, gameText(texts, endGame_ ? (chapter_ ? 198 : 190) : 197), this);
    if (!endGame_) {
        const Building& b = game.buildings()[building_];
        // The building as on the map (with its shadow), standing at the middle
        // of its picture area 35 pixels above the bottom; its name below.
        if (const ItemArchive* a = nationSprites[static_cast<std::size_t>(nations[static_cast<std::size_t>(b.player % 7)] & 3)]) {
            const int picture = 250 + 5 * buildingType(b.type).gfx(), color = 128 + 4 * (b.player % 7);
            ui.sprite(*a, picture + 1, f.x + 100, f.y + 107, color, palette);
            ui.sprite(*a, picture, f.x + 100, f.y + 107, color, palette);
        }
        const std::string name = gameText(names, static_cast<std::size_t>(50 + b.type));
        ui.text(f.x + 100 - ui.textWidth(name) / 2, f.y + 124, name);
    }
    for (const ConfirmButton& c : endGame_ ? std::span<const ConfirmButton>(kEndGameButtons) : std::span<const ConfirmButton>(kDemolishButtons)) {
        const SDL_FRect r = at(f, c.r);
        ui.button(r, c.back);
        ui.ioIcon(c.icon, r);
        if (c.tip >= 0) ui.tip(r, gameText(texts, static_cast<std::size_t>(c.tip)));
    }
}

ConfirmWindow::Choice ConfirmWindow::click(float x, float y, float sw, float sh, bool* inside) {
    const SDL_FRect f = frame(sw, sh);
    *inside = open_ && hit(f, x, y);
    if (!*inside) return Choice::None;
    if (closeHit(f, x, y)) {
        open_ = false;
        return Choice::Cancel;
    }
    for (const ConfirmButton& c : endGame_ ? std::span<const ConfirmButton>(kEndGameButtons) : std::span<const ConfirmButton>(kDemolishButtons))
        if (hit(at(f, c.r), x, y)) {
            if (c.choice != Choice::GoTo) open_ = false;
            return c.choice;
        }
    return Choice::None;
}

}  // namespace s2
