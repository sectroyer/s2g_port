// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/info_window.h"

#include "render/overview_windows.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace s2 {

namespace {

constexpr int kBack = 0;  // grey stone buttons, as the game's windows have
constexpr int kIconDemolish = 23, kIconHelp = 225;  // io005, io207
// The game's building windows (IO.DAT index = ioNNN + 18).
constexpr int kIconGoTo = 107, kIconPage = 84, kIconBoatsMode = 219, kIconShipsMode = 218, kIconExpedition = 176;
// A harbour preparing an expedition.
bool preparing(const Game& game, const Building& b) { return b.harbour < game.harbours().size() && game.harbours()[b.harbour].expedition; }

constexpr int kIconStoreOut = 211, kIconStoreNot = 212, kIconSelectAll = 223, kMarkOut = 221, kMarkNot = 222;
constexpr int kIconWorking = 196, kIconStopped = 197;
constexpr int kIconCoins = 227, kIconNoCoins = 226;  // io301, io300 (IO.DAT has them in 208/209's places)
constexpr int kFrame = 2298, kPlate = 2299;  // map archive: an item's frame, a count's plate

std::string gameName(const TextArchive* names, std::size_t i) {
    if (names && i < names->strings.size() && names->strings[i]) return *names->strings[i];
    return {};
}

}  // namespace

void InfoWindow::openBuilding(u16 building, float x, float y) {
    open_ = true, building_ = building, x_ = x, y_ = y, page_ = 0;
    dx = dy = 0;  // opens where it was asked for
    storeMode_ = Building::kStoreOut, storeAll_ = false;
}

void InfoWindow::layout(const Game& game, int viewer) {
    buttons_.clear();
    if (building_ >= game.buildings().size() || !game.buildings()[building_].used || game.buildings()[building_].player != viewer) {
        close();
        return;
    }
    layoutOwn(game.buildings()[building_]);
}

void InfoWindow::draw(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* names, const TextArchive* texts) {
    if (!isOpen()) return;
    layout(game, viewer);
    if (!isOpen()) return;
    drawOwn(ui, game, game.buildings()[building_], nation, names, texts);
}

// The game's building windows: 226 x 194 (a site, a workshop, a military
// building) or 167 x 416 (storehouses), the content drawn in a panel from
// (11, 22); at the bottom (h - 47) help, demolish (not the headquarters),
// what the building has, and on the right "go to".
void InfoWindow::layoutOwn(const Building& b) {
    const BuildingTypeInfo& info = buildingType(b.type);
    const bool store = b.finished && info.category() == 2;
    const float w = store ? 167 : 226, h = store ? 416 : 194;
    frame_ = moved({x_, y_, w, h});
    auto add = [&](Action a, int icon, float x, float y, float bw, float bh, int tip) {
        buttons_.push_back({a, icon, {frame_.x + x, frame_.y + y, bw, bh}, tip});
    };
    const float by = h - 47;
    add(Action::GoTo, kIconGoTo, w - 47, by, 30, 32, 219);
    add(Action::Help, kIconHelp, 16, by, 30, 32, 504);
    float x = 16, bw = 30;
    if (b.type != kBuildingHeadquarters) {
        x += 34, bw = 34;
        add(Action::Demolish, kIconDemolish, x, by, bw, 32, 503);
    }
    if (!b.finished) return;
    if (info.category() == 2) {
        x += bw;
        if (b.type == kBuildingHeadquarters) bw = 66, x += 4;
        add(Action::NextPage, kIconPage, x, by, bw, 32, 502);
        // The row above: the two settings the items' clicks change, select
        // all, a harbour's expedition.
        const bool harbour = b.type == 23;
        const float step = std::floor((w - 32) / (harbour ? 4 : 3));
        float rx = 16;
        add(Action::StoreOut, kIconStoreOut, rx, h - 81, step - 2, 32, 547), rx += step + 2;
        add(Action::StoreNot, kIconStoreNot, rx, h - 81, step - 2, 32, 548), rx += step + 2;
        add(Action::SelectAll, kIconSelectAll, rx, h - 81, step - 2, 32, 553), rx += step + 2;
        if (harbour) add(Action::Expedition, kIconExpedition, rx, h - 81, step - 2, 32, 535);
        return;
    }
    x += bw + 6;
    if (info.military()) {
        add(Action::Production, b.stopped ? kIconNoCoins : kIconCoins, x, by, 32, 32, 273);
        return;
    }
    if (b.type == 16) {  // the shipyard: boats or ships
        add(Action::ShipMode, b.shipMode ? kIconShipsMode : kIconBoatsMode, x, by, 48, 32, 519);
        x += 54;
    }
    if (info.product() != 0xFF || b.type == 1) add(Action::Production, b.stopped ? kIconStopped : kIconWorking, x, by, 32, 32, 545);
}

void InfoWindow::drawOwn(Ui& ui, const Game& game, const Building& b, int nation, const TextArchive* names, const TextArchive* texts) {
    const BuildingTypeInfo& info = buildingType(b.type);
    ui.window(frame_, gameName(names, static_cast<std::size_t>(50 + b.type)), this);
    const float px = frame_.x + 11, py = frame_.y + 22;  // the panel
    const float pw = frame_.w - 10, ph = frame_.h;
    auto centred = [&](float y, const std::string& t, int colour = Ui::kTextYellow) {
        ui.text(px + (pw - ui.textWidth(t)) / 2, py + y, t, Ui::FontSize::Normal, colour);
    };
    auto picture = [&](float bottom) {
        const int pic = 250 + 5 * info.gfx();
        ui.nationSprite(nation, pic + 1, px + pw / 2, py + ph - bottom, -1);
        ui.nationSprite(nation, pic, px + pw / 2, py + ph - bottom, b.player);
    };
    // A row of `n` places for a ware, `step` apart and centred, darkened,
    // with as many of them filled as there are.
    auto wareRow = [&](int ware, int n, int held, float x0, float y, float step) {
        const int pic = 2250 + wareGraphic(ware);
        for (int j = 0; j < n; ++j) ui.mapSprite(pic, px + x0 + step * static_cast<float>(j), py + y);
        ui.shade({px + x0 - 12, py + y - 12, step * static_cast<float>(n), 24});
        for (int j = 0; j < held; ++j) ui.mapSprite(pic, px + x0 + step * static_cast<float>(j), py + y);
    };
    auto framed = [&](int pic, float x, float y) {
        ui.mapSprite(kFrame, px + x, py + y);
        ui.mapSprite(pic, px + x, py + y);
    };
    if (!b.finished) {
        picture(85);
        centred(22 - 4, gameName(texts, 505));
    } else if (info.category() == 2) {
        drawStore(ui, b, names, texts);
    } else if (info.military()) {
        picture(90);
        framed(2250 + wareGraphic(28), 17, 17);  // a sword and a shield
        framed(2250 + wareGraphic(29), pw - 31, 17);
        for (int i = 0; i < 4 && info.input(i) != 0xFF; ++i) {
            const int n = info.inputCapacity(i);
            wareRow(info.input(i), n, b.inputs[static_cast<std::size_t>(i)], static_cast<float>(113 - 11 * n), 50 + 28 * static_cast<float>(i), 22);
        }
        // The soldiers, weakest first, in a row of the room there is.
        const int room = info.soldierCapacity();
        const float x0 = static_cast<float>(113 - 11 * room);
        ui.shade({px + x0 - 12, py + 76, 22 * static_cast<float>(room), 24});
        int k = 0;
        for (int r = 0; r < 5; ++r)
            for (int n = 0; n < b.soldiers[static_cast<std::size_t>(r)]; ++n, ++k)
                ui.mapSprite(jobPicture(kFirstSoldierJob + r), px + x0 + 22 * static_cast<float>(k), py + 88);
    } else {
        picture(105);
        const bool mine = b.type >= 18 && b.type <= 21;  // their food in one row
        for (int i = 0; i < 4 && info.input(i) != 0xFF; ++i) {
            const int n = info.inputCapacity(i), held = b.inputs[static_cast<std::size_t>(i)];
            if (mine) wareRow(info.input(i), n, held, static_cast<float>(113 - 36 * n) + 48 * static_cast<float>(i), 50, 24);
            else wareRow(info.input(i), n, held, static_cast<float>(113 - 12 * n), 50 + 28 * static_cast<float>(i), 24);
        }
        if (info.workerJob() != 0xFF) {
            framed(jobPicture(info.workerJob()), 17, 17);
            // Not occupied: no worker at all. One out at work (in the woods, at the
            // water, carrying a ware to the flag) still belongs to it.
            const bool out = !b.workerHome && std::any_of(game.figures().all().begin(), game.figures().all().end(), [&](const Figure& f) {
                return f.used && f.building == building_ &&
                       (f.state == FigureState::GoingOut || f.state == FigureState::Working || f.state == FigureState::Returning ||
                        f.state == FigureState::CarryingOut);
            });
            if (!b.workerHome && !out) centred(28, gameName(texts, 544), Ui::kTextRed);
        }
        if (b.type == 8) framed(jobPicture(27), pw - 31, 17);  // the donkey breeder's donkeys
        else
            for (int i = 0; i < 2; ++i) {
                const int ware = info.raw[static_cast<std::size_t>(4 + i)];
                if (ware == 0xFF) break;
                framed(2250 + wareGraphic(ware), pw - 24 * static_cast<float>(i + 1) - 7, 17);
            }
        if (info.product() != 0xFF || b.type == 1) {
            const SDL_FRect bar{frame_.x + 59, frame_.y + 31, 106, 16};
            ui.button(bar, 0, true);
            const int v = std::clamp(b.productivity, 0, 100);
            const float fw = (bar.w - 6) * static_cast<float>(v) / 100.0f;
            if (fw >= 1) ui.fill({bar.x + 3, bar.y + 3, fw, bar.h - 6}, v < 15 ? 0x89 : v < 50 ? 5 : 45);
            const std::string t = std::to_string(v) + "%";
            ui.text(bar.x + (bar.w - ui.textWidth(t, Ui::FontSize::Small)) / 2, bar.y + 4, t, Ui::FontSize::Small);
            // (The port's own:) nothing left to find - a mine, well, quarry or fisher that
            // stopped for good - says so under the bar in red, with its letter's words, so
            // that it is told from its neighbours.
            if (b.exhausted) {
                const int letter = b.type == 30 ? 482 : b.type == 3 ? 488 : b.type == 2 ? 489 : 481;
                std::string w = gameName(texts, letter);
                std::replace(w.begin(), w.end(), '@', ' ');  // the letters' line break
                if (!w.empty() && (w.back() == '!' || w.back() == '.')) w.pop_back();
                // Too wide for the panel (on a small screen): the first word goes, then
                // words from the middle, keeping the first and the last
                // ("Ta kopalnia została wyczerpana" -> "Kopalnia wyczerpana").
                auto tooWide = [&] { return ui.textWidth(w, Ui::FontSize::Small) > pw - 40; };
                if (std::size_t sp = w.find(' '); tooWide() && sp != std::string::npos) {
                    w.erase(0, sp + 1);
                    if (!w.empty() && w[0] >= 'a' && w[0] <= 'z') w[0] = static_cast<char>(w[0] - 'a' + 'A');
                }
                for (std::size_t a, z; tooWide() && (a = w.find(' ')) != std::string::npos && (z = w.find(' ', a + 1)) != std::string::npos;)
                    w.erase(a, z - a);
                if (!w.empty()) ui.text(px + (pw - ui.textWidth(w, Ui::FontSize::Small)) / 2, bar.y + bar.h + 2, w, Ui::FontSize::Small, Ui::kTextRed);
            }
        }
    }
    for (const Button& bt : buttons_) {
        bool pressed = false;
        if (bt.action == Action::StoreOut) pressed = storeMode_ == Building::kStoreOut;
        if (bt.action == Action::StoreNot) pressed = storeMode_ == Building::kStoreNot;
        // The reserve page has no use for the store buttons: they are greyed.
        // While an expedition is prepared its button is greyed too.
        const bool off = (page_ == 2 && (bt.action == Action::StoreOut || bt.action == Action::StoreNot || bt.action == Action::SelectAll)) ||
                         (bt.action == Action::Expedition && preparing(game, b));
        ui.button(bt.r, kBack, pressed, off);
        const int tip = bt.tip;
        if (tip >= 0) ui.tip(bt.r, gameName(texts, static_cast<std::size_t>(tip)));
        ui.ioIcon(bt.icon, bt.r, off);
    }
    if (info.category() == 2 && b.finished) {
        const std::string tip = ui.currentTip();
        ui.text(frame_.x + 12 + (frame_.w - 24 - ui.textWidth(tip, Ui::FontSize::Normal)) / 2, frame_.y + 305 + 6, tip, Ui::FontSize::Normal);
    }
}

// A storehouse's page: its wares or people like the inventory, with the
// marks of their settings, or the headquarters' reserve.
void InfoWindow::drawStore(Ui& ui, const Building& b, const TextArchive* names, const TextArchive* texts) {
    static constexpr int kPeopleOrder[kJobTypes] = {0,  19, 20, 1,  3,  5,  2,  6,  4,  7,  13, 14, 8,  9,  10,
                                                    12, 11, 15, 18, 16, 17, 28, 21, 27, 29, 22, 23, 24, 25, 26};
    const float px = frame_.x + 11, py = frame_.y + 22;
    if (page_ == 2) {
        const std::string title = gameName(texts, 272);
        ui.text(px + (frame_.w - 10 - ui.textWidth(title)) / 2, py + 65 - 4, title);
        for (int r = 0; r < 5; ++r) {
            const auto k = static_cast<std::size_t>(r);
            const float y = 30 * static_cast<float>(r);
            ui.mapSprite(kFrame, px + 22, py + 98 + y);
            ui.mapSprite(jobPicture(kFirstSoldierJob + r), px + 22, py + 98 + y);
            const std::string n = std::to_string(b.reserveHeld[k]) + "/" + std::to_string(b.reserveWanted[k]);
            ui.text(px + 98 - ui.textWidth(n), py + 92 + y - 4, n);
            for (int plus = 0; plus < 2; ++plus) {
                const SDL_FRect bt = reserveButton(r, plus);
                ui.button(bt, kBack);
                const std::string label = plus ? "+" : "-";
                ui.text(bt.x + (bt.w - ui.textWidth(label)) / 2, bt.y + 5, label);
                ui.tip(bt, gameName(names, static_cast<std::size_t>(142 + r)));  // the rank's name
            }
        }
        return;
    }
    const int n = page_ == 0 ? kWareTypes : kJobTypes;
    for (int i = 0; i < n; ++i) {
        const SDL_FPoint p = InventoryWindow::item(i);
        const float x = px + p.x, y = py + p.y - 8;
        const int what = page_ == 0 ? i : kPeopleOrder[i];
        const auto k = static_cast<std::size_t>(what);
        ui.mapSprite(kFrame, x, y);
        ui.mapSprite(page_ == 0 ? 2250 + wareGraphic(what) : jobPicture(what), x, y);
        ui.mapSprite(kPlate, x, y + 18);
        const u8 set = page_ == 0 ? b.storeWares[k] : b.storePeople[k];
        if (set & Building::kStoreNot) ui.ioSprite(kMarkNot, x + 8, y - 7);
        if (set & Building::kStoreOut) ui.ioSprite(kMarkOut, x + 8, y + 7);
        const int count = page_ == 0 ? b.stock.wares[k] : b.stock.people[k];
        const std::string label = std::to_string(count);
        ui.text(x + 13 - ui.textWidth(label, Ui::FontSize::Small), y + 15, label, Ui::FontSize::Small, count ? Ui::kTextYellow : Ui::kTextRed);
    }
}

std::optional<InfoWindow::Action> InfoWindow::click(float x, float y, const Game& game, int viewer, bool* inside) {
    *inside = false;
    if (!isOpen()) return std::nullopt;
    layout(game, viewer);
    if (!isOpen()) return std::nullopt;
    *inside = x >= frame_.x && x < frame_.x + frame_.w && y >= frame_.y && y < frame_.y + frame_.h;
    if (!*inside) return std::nullopt;
    SDL_FRect c = Ui::closeButton(frame_);
    if (x >= c.x && x < c.x + c.w && y >= c.y && y < c.y + c.h) {
        close();
        return std::nullopt;
    }
    auto in = [&](SDL_FRect r) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; };
    const Building* b = &game.buildings()[building_];
    for (const Button& bt : buttons_) {
        if (!in(bt.r)) continue;
        switch (bt.action) {
            case Action::NextPage:
                page_ = (page_ + 1) % (b && b->type == kBuildingHeadquarters ? 3 : 2);
                return std::nullopt;
            case Action::StoreOut:
                if (page_ != 2) storeMode_ = Building::kStoreOut;
                return std::nullopt;
            case Action::StoreNot:
                if (page_ != 2) storeMode_ = Building::kStoreNot;
                return std::nullopt;
            case Action::SelectAll:
                if (page_ == 2) return std::nullopt;
                storeAll_ = !storeAll_;
                return Action::StoreAll;
            case Action::ShipMode:
            case Action::Production: return bt.action;  // the window stays
            case Action::Expedition:
                if (b && preparing(game, *b)) return std::nullopt;
                return bt.action;
            default: break;
        }
        // Help and demolish leave the window open behind what they open, as the game's do.
        if (bt.action != Action::Help && bt.action != Action::Demolish) close();
        return bt.action;
    }
    // The reserve page's less and more.
    if (page_ == 2 && b->type == kBuildingHeadquarters) {
        for (int r = 0; r < 5; ++r)
            for (int plus = 0; plus < 2; ++plus)
                if (in(reserveButton(r, plus))) {
                    reserveRank_ = r;
                    return plus ? Action::ReserveMore : Action::ReserveLess;
                }
        return std::nullopt;
    }
    // A storehouse's items: a click switches the item's setting.
    if (b->finished && buildingType(b->type).category() == 2) {
        const int n = page_ == 0 ? kWareTypes : kJobTypes;
        static constexpr int kPeopleOrder[kJobTypes] = {0,  19, 20, 1,  3,  5,  2,  6,  4,  7,  13, 14, 8,  9,  10,
                                                        12, 11, 15, 18, 16, 17, 28, 21, 27, 29, 22, 23, 24, 25, 26};
        for (int i = 0; i < n; ++i)
            if (in(itemRect(i))) {
                storeItem_ = page_ == 0 ? i : kPeopleOrder[i];
                return Action::StoreItem;
            }
    }
    return std::nullopt;
}

// The game's reserve buttons: less at x 52, more at x 116, 30 apart from y 109.
SDL_FRect InfoWindow::reserveButton(int rank, int plus) const {
    return {frame_.x + (plus ? 116 : 52), frame_.y + 109 + 30 * static_cast<float>(rank), 24, 24};
}

SDL_FRect InfoWindow::itemRect(int i) const {
    const SDL_FPoint p = InventoryWindow::item(i);
    return {frame_.x + p.x, frame_.y + p.y, 28, 40};
}

}  // namespace s2
