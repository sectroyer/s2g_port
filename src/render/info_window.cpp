// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/info_window.h"

#include <algorithm>
#include <string>

namespace s2 {

namespace {

constexpr float kWidth = 240;
constexpr float kLine = 22;
constexpr int kBack = 0;  // grey stone buttons, as the game's windows have
// IO.DAT icons.
constexpr int kIconRoad = 44;      // a road: build a road
constexpr int kIconDemolish = 23;  // burning house
constexpr int kIconAttack = 25;    // crossed swords
constexpr int kIconRemove = 40;    // red cross
constexpr int kIconGeologist = 20; // a settler: send a geologist
constexpr int kIconScout = 96;     // a scout: send scouts
constexpr int kIconPeople = 20;    // the same settler: the people page
constexpr int kIconHelp = 225;    // IO.DAT: a question mark
constexpr int kJobIcons = 2300;    // map archive: one picture per job
// The reserve page: the ranks' pictures on their background (map archive),
// less and more (IO.DAT) on red and green buttons.
constexpr int kRankBack = 2298, kRankIcons = 2321, kIconMore = 138, kIconLess = 139, kBackRed = 2, kBackGreen2 = 6;
constexpr int kIconBoats = 92, kIconShips = 218;  // a shipyard's mode
constexpr int kIconExpedition = 175;              // a ship with an anchor
// Storehouse settings: send out (a sack), take no more in (a barred door),
// select all; the small marks on items set so.
constexpr int kIconStoreOut = 211, kIconStoreNot = 212, kIconSelectAll = 223, kMarkOut = 221, kMarkNot = 222;
// Production on / stopped (gears), a military building's coins on / stopped.
constexpr int kIconWorking = 196, kIconStopped = 197, kIconCoins = 227, kIconNoCoins = 226;

std::string gameName(const TextArchive* names, std::size_t i) {
    if (names && i < names->strings.size() && names->strings[i]) return *names->strings[i];
    return {};
}

int countSoldiers(const Building& b) {
    int n = 0;
    for (int k : b.soldiers) n += k;
    return n;
}

}  // namespace

void InfoWindow::openBuilding(u16 building, float x, float y) {
    kind_ = Kind::Building, building_ = building, x_ = x, y_ = y, page_ = 0;
    dx = dy = 0;  // opens where it was asked for
    selected_.fill(false);
}

void InfoWindow::openFlag(u16 flag, float x, float y) { kind_ = Kind::Flag, flag_ = flag, x_ = x, y_ = y, dx = dy = 0; }

void InfoWindow::layout(const Game& game, int viewer) {
    buttons_.clear();
    float rows = 0;
    std::vector<std::pair<Action, int>> buttons;
    if (kind_ == Kind::Flag) {
        const Flag* f = game.network().flag(flag_);
        if (!f) {
            close();
            return;
        }
        buttons = {{Action::BuildRoad, kIconRoad}, {Action::SendGeologist, kIconGeologist}, {Action::SendScout, kIconScout}, {Action::RemoveFlag, kIconRemove}};
        rows = 1;
    } else {
        if (building_ >= game.buildings().size() || !game.buildings()[building_].used) {
            close();
            return;
        }
        const Building& b = game.buildings()[building_];
        const BuildingTypeInfo& info = buildingType(b.type);
        if (b.player != viewer) {
            if (info.military() || b.type == kBuildingHeadquarters) buttons = {{Action::Attack, kIconAttack}};
            rows = 1;
        } else {
            // The game's help on the building (a question mark), then demolish.
            buttons = {{Action::Help, kIconHelp}};
            if (b.type != kBuildingHeadquarters) buttons.push_back({Action::Demolish, kIconDemolish});
            if (info.category() == 2 && b.finished) {
                rows = 8;  // the stock: 31 wares or 30 jobs in rows of 4
                buttons.insert(buttons.begin(), {Action::NextPage, kIconPeople});
                buttons.insert(buttons.begin() + 1, {{Action::StoreOut, kIconStoreOut}, {Action::StoreNot, kIconStoreNot}, {Action::SelectAll, kIconSelectAll}});
                if (b.type == 23) buttons.insert(buttons.begin() + 4, {Action::Expedition, kIconExpedition});
            }
            else if (b.type == 16 && b.finished) {
                rows = 3;
                buttons.insert(buttons.begin(), {Action::ShipMode, b.shipMode ? kIconShips : kIconBoats});
            }
            else if (info.military()) rows = 4;
            else rows = 3;
            // Production (or coins) on and off: the button shows what it is now.
            if (b.finished && info.category() != 2 && (info.military() || info.workerJob() != 0xFF))
                buttons.insert(buttons.begin(), {Action::Production, info.military() ? (b.stopped ? kIconNoCoins : kIconCoins)
                                                                                      : (b.stopped ? kIconStopped : kIconWorking)});
        }
    }
    float h = Ui::kTitleHeight + Ui::kBottomHeight + 8 + rows * kLine + (buttons.empty() ? 0 : 40);
    const float w = std::max(kWidth, static_cast<float>(buttons.size()) * 40 + 2 * Ui::kSideWidth + 12);
    frame_ = moved({x_, y_, w, h});
    float bx = frame_.x + Ui::kSideWidth + 6;
    for (auto [a, icon] : buttons) {
        buttons_.push_back({a, icon, {bx, frame_.y + h - Ui::kBottomHeight - 38, 36, 34}});
        bx += 40;
    }
}

void InfoWindow::draw(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* names, const TextArchive* texts) {
    if (!isOpen()) return;
    layout(game, viewer);
    if (!isOpen()) return;
    const float x0 = frame_.x + Ui::kSideWidth + 6;
    float y = frame_.y + Ui::kTitleHeight + 6;
    auto line = [&](const std::string& s, float dx = 0) { ui.text(x0 + dx, y + 4, s); };
    if (kind_ == Kind::Flag) {
        const Flag* f = game.network().flag(flag_);
        ui.window(frame_, "", this);
        int wares = 0;
        for (u16 w : f->wares) wares += w != kNone;
        line(std::to_string(wares) + " / 8");
    } else {
        const Building& b = game.buildings()[building_];
        const BuildingTypeInfo& info = buildingType(b.type);
        ui.window(frame_, gameName(names, static_cast<std::size_t>(50 + b.type)), this);
        if (info.category() != 2)
            ui.buildingIcon(nation, info.gfx(), {frame_.x + frame_.w - Ui::kSideWidth - 50, frame_.y + Ui::kTitleHeight + 2, 46, 40});
        if (b.player != viewer) {
            if (info.military()) line(std::to_string(countSoldiers(b)));
        } else if (!b.finished) {
            // Construction: boards and stones built in / needed.
            for (int k = 0; k < 2; ++k) {
                ui.wareIcon(k == 0 ? kWareBoards : kWareStones, {x0, y, 20, kLine});
                line(std::to_string(b.builtIn[static_cast<std::size_t>(k)]) + " / " + std::to_string(info.material(k)) + "  (" +
                         std::to_string(b.delivered[static_cast<std::size_t>(k)]) + ")",
                     26);
                y += kLine;
            }
        } else if (info.category() == 2 && page_ == 2) {
            // The headquarters' reserve (text 272): per rank its picture, less,
            // held/wanted and more.
            const std::string title = gameName(texts, 272);
            ui.text(frame_.x + (frame_.w - ui.textWidth(title)) / 2, y, title);
            for (int r = 0; r < 5; ++r) {
                const auto k = static_cast<std::size_t>(r);
                const SDL_FRect less = reserveButton(r, 0), more = reserveButton(r, 1);
                const SDL_FRect pic{less.x - 26, less.y + 2, 20, 20};
                ui.mapIcon(kRankBack, pic);
                ui.mapIcon(kRankIcons + r, pic);
                ui.button(less, kBackRed);
                ui.ioIcon(kIconLess, less);
                ui.tip(less, gameName(texts, 270));
                ui.button(more, kBackGreen2);
                ui.ioIcon(kIconMore, more);
                ui.tip(more, gameName(texts, 269));
                const std::string n = std::to_string(b.reserveHeld[k]) + "/" + std::to_string(b.reserveWanted[k]);
                ui.text((less.x + less.w + more.x - ui.textWidth(n)) / 2, less.y + 6, n);
            }
        } else if (info.category() == 2) {
            // The stock, four wares (or jobs) per row.
            const int n = page_ == 0 ? kWareTypes : kJobTypes;
            for (int i = 0; i < n; ++i) {
                float cx = x0 + static_cast<float>(i % 4) * 52, cy = y + static_cast<float>(i / 4) * kLine;
                const auto k = static_cast<std::size_t>(i);
                if (selected_[k]) ui.button(itemRect(i), kBack, true);
                const u8 set = page_ == 0 ? b.storeWares[k] : b.storePeople[k];
                if (set & Building::kStoreOut) ui.ioIcon(kMarkOut, {cx + 38, cy, 12, 12});
                if (set & Building::kStoreNot) ui.ioIcon(kMarkNot, {cx + 38, cy + 10, 12, 12});
                if (page_ == 0) ui.wareIcon(i, {cx, cy, 20, kLine});
                else ui.mapIcon(kJobIcons + i, {cx, cy, 20, kLine});
                ui.text(cx + 22, cy + 4, std::to_string(page_ == 0 ? b.stock.wares[k] : b.stock.people[k]), Ui::FontSize::Small);
            }
        } else if (info.military()) {
            // Soldiers by rank, with the game's rank names (texts 142..146).
            for (std::size_t r = 0; r < b.soldiers.size(); ++r) {
                if (b.soldiers[r] == 0) continue;
                line(std::to_string(b.soldiers[r]) + "  " + gameName(names, 142 + r));
                y += kLine - 6;
            }
            y += 6;
            ui.wareIcon(15, {x0, y, 20, kLine});  // coins
            line(std::to_string(b.inputs[0]), 26);
        } else {
            // Inputs (in store / capacity), then the product.
            float cx = x0;
            for (int k = 0; k < 4; ++k) {
                int ware = info.input(k);
                if (ware == 0xFF) break;
                ui.wareIcon(ware, {cx, y, 20, kLine});
                ui.text(cx + 22, y + 4, std::to_string(b.inputs[static_cast<std::size_t>(k)]) + "/" + std::to_string(info.inputCapacity(k)),
                        Ui::FontSize::Small);
                cx += 56;
            }
            y += kLine;
            if (info.product() != 0xFF) {
                ui.wareIcon(info.product(), {x0, y, 20, kLine});
                int out = 0;
                for (u8 o : b.outputs) out += o != 0xFF;
                line(std::to_string(out), 26);
            }
            y += kLine;
            // The worker (job name, texts 120 + job), or a question mark while there is none.
            int job = info.workerJob();
            if (job != 0xFF) line((b.workerHome || b.waiting ? "" : "? ") + gameName(names, static_cast<std::size_t>(120 + job)));
        }
    }
    for (const Button& bt : buttons_) {
        // A harbour preparing an expedition shows its button pressed.
        bool pressed = false;
        if (bt.action == Action::Expedition && kind_ == Kind::Building) {
            const Building& b = game.buildings()[building_];
            pressed = b.harbour < game.harbours().size() && game.harbours()[b.harbour].expedition;
        }
        ui.button(bt.r, kBack, pressed);
        // Its name (ONGAME.ENG): what the game shows for it.
        int tipText = -1;
        switch (bt.action) {
            case Action::BuildRoad: tipText = 246; break;
            case Action::RemoveFlag: tipText = 508; break;
            case Action::Demolish: tipText = 503; break;
            case Action::Attack: tipText = 509; break;
            case Action::SendGeologist: tipText = 506; break;
            case Action::SendScout: tipText = 507; break;
            case Action::NextPage: tipText = 502; break;
            case Action::ShipMode: tipText = 519; break;
            case Action::Expedition: tipText = pressed ? 552 : 535; break;
            case Action::Production: tipText = 545; break;
            case Action::StoreOut: tipText = 547; break;
            case Action::StoreNot: tipText = 548; break;
            case Action::SelectAll: tipText = 553; break;
            case Action::ReserveLess:
            case Action::ReserveMore: break;  // (not bottom buttons)
            case Action::Help: tipText = 183; break;
        }
        if (tipText >= 0) ui.tip(bt.r, gameName(texts, static_cast<std::size_t>(tipText)));
        // The next page's picture: people, then (the headquarters) the reserve, then wares.
        const bool hq = kind_ == Kind::Building && game.buildings()[building_].type == kBuildingHeadquarters;
        if (bt.action == Action::NextPage && page_ == 1 && hq) ui.mapIcon(kRankIcons, bt.r);
        else if (bt.action == Action::NextPage && page_ >= 1) ui.wareIcon(kWareBoards, bt.r);
        else ui.ioIcon(bt.icon, bt.r);
    }
}

std::optional<InfoWindow::Action> InfoWindow::click(float x, float y, const Game& game, int viewer, bool* inside) {
    *inside = false;
    if (!isOpen()) return std::nullopt;
    layout(game, viewer);
    *inside = x >= frame_.x && x < frame_.x + frame_.w && y >= frame_.y && y < frame_.y + frame_.h;
    if (!*inside) return std::nullopt;
    SDL_FRect c = Ui::closeButton(frame_);
    if (x >= c.x && x < c.x + c.w && y >= c.y && y < c.y + c.h) {
        close();
        return std::nullopt;
    }
    for (const Button& b : buttons_)
        if (x >= b.r.x && x < b.r.x + b.r.w && y >= b.r.y && y < b.r.y + b.r.h) {
            if (b.action == Action::NextPage) {
                const bool hq = game.buildings()[building_].type == kBuildingHeadquarters;
                page_ = (page_ + 1) % (hq ? 3 : 2);
                selected_.fill(false);
                return std::nullopt;
            }
            if (b.action == Action::SelectAll) {
                const int n = page_ == 0 ? kWareTypes : kJobTypes;
                const bool all = std::all_of(selected_.begin(), selected_.begin() + n, [](bool v) { return v; });
                for (int i = 0; i < n; ++i) selected_[static_cast<std::size_t>(i)] = !all;
                return std::nullopt;
            }
            if (b.action == Action::StoreOut || b.action == Action::StoreNot) return b.action;  // the window stays
            close();
            return b.action;
        }
    // The reserve page's less and more.
    if (kind_ == Kind::Building && page_ == 2 && building_ < game.buildings().size() && game.buildings()[building_].player == viewer)
        for (int r = 0; r < 5; ++r)
            for (int plus = 0; plus < 2; ++plus) {
                const SDL_FRect bt = reserveButton(r, plus);
                if (x >= bt.x && x < bt.x + bt.w && y >= bt.y && y < bt.y + bt.h) {
                    reserveRank_ = r;
                    return plus ? Action::ReserveMore : Action::ReserveLess;
                }
            }
    if (page_ == 2) return std::nullopt;
    // A storehouse's items: a click selects or deselects one.
    if (kind_ == Kind::Building && building_ < game.buildings().size() && game.buildings()[building_].player == viewer &&
        buildingType(game.buildings()[building_].type).category() == 2 && game.buildings()[building_].finished) {
        const int n = page_ == 0 ? kWareTypes : kJobTypes;
        for (int i = 0; i < n; ++i) {
            SDL_FRect r = itemRect(i);
            if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) selected_[static_cast<std::size_t>(i)] = !selected_[static_cast<std::size_t>(i)];
        }
    }
    return std::nullopt;
}

SDL_FRect InfoWindow::reserveButton(int rank, int plus) const {
    const float cx = frame_.x + frame_.w / 2, y = frame_.y + Ui::kTitleHeight + 30 + static_cast<float>(rank) * 30;
    return {plus ? cx + 30 : cx - 34, y, 24, 24};
}

SDL_FRect InfoWindow::itemRect(int i) const {
    const float x0 = frame_.x + Ui::kSideWidth + 6, y0 = frame_.y + Ui::kTitleHeight + 6;
    return {x0 + static_cast<float>(i % 4) * 52 - 2, y0 + static_cast<float>(i / 4) * kLine, 50, kLine};
}

}  // namespace s2
