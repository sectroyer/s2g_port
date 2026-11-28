// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/action_window.h"

#include "sim/build_quality.h"
#include "sim/roads.h"

#include <algorithm>
#include <array>

namespace s2 {

namespace {

// IO.DAT pictures: the tabs (build, erect a flag, dig up a road), the size
// tabs (hut, house, castle, mine) and the big buttons.
// (The game's tab table: ioNNN, IO.DAT NNN + 18.)
constexpr int kTabBuild = 18, kTabFlag = 45, kTabRoad = 19, kTabDisplay = 36, kTabFlagNode = 70;
constexpr int kObserveButton = 108, kNamesButton = 224, kHomeButton = 180;
// The flag's: build a road, remove the flag, a geologist, a scout (io047, io100, io002, io078).
constexpr int kRoadButton = 65, kRemoveFlagButton = 118, kGeologistButton = 20, kScoutButton = 96;
constexpr int kTipFlagNode = 234, kTipBuildRoad = 246, kTipGeologist = 254, kTipScout = 255;
// Building a road: erect a flag (io052), stop building the road (io092).
constexpr int kStopRoadButton = 110, kTipStopRoad = 259;
// Next to water: a landing flag (io076) instead of a flag, and a flag's water way (io077).
constexpr int kLandingFlagButton = 94, kTipLandingFlag = 245, kWaterWayButton = 95, kTipWaterWay = 248;
// The attack: its tab, less, more, strong, weak, the quick counts (204..207), attack.
constexpr int kTabAttack = 25, kIconLess = 139, kIconMore = 138, kIconStrong = 30, kIconWeak = 31, kIconCount = 204, kIconAttack = 25;
constexpr int kBackRed = 2, kBackRed2 = 8;  // attack; strong and weak
// ONGAME.ENG: no attack possible, the number, strong, weak, more, less, attack!, the tab.
constexpr int kTipNone = 265, kTipCount = 266, kTipStrong = 267, kTipWeak = 268, kTipMore = 269, kTipLess = 270, kTipAttack = 271, kTipAttackTab = 236;
constexpr std::array<int, 4> kSizeIcon = {67, 68, 69, 76};
constexpr int kFlagButton = 70, kCutRoadButton = 32;
// Button textures: the tabs red, the chosen one green; choices grey stone.
constexpr int kBackTab = 2, kBackTabOn = 4, kBackStone = 0;
// ONGAME.ENG: the window, the tabs' names, the buttons'.
constexpr int kTitle = 156, kTipBuild = 230, kTipFlag = 231, kTipRoad = 235, kTipErect = 243, kTipDisplay = 252, kTipObserve = 158, kTipNames = 257, kTipHome = 258;
constexpr std::array<int, 4> kSizeTip = {239, 240, 241, 242};

// The buildings of each size, in the game's order.
const std::array<std::vector<int>, 4> kBySize = {{
    {0, 1, 2, 3, 4, 25, 26, 29, 30},                // huts: woodcutter .. lookout tower, well
    {5, 9, 10, 11, 12, 13, 14, 15, 16, 17, 22, 27, 31},  // houses: sawmill .. storehouse, watchtower, catapult
    {6, 7, 8, 28, 23},                              // castles: farm, pig farm, donkey breeder, fortress, harbour
    {18, 19, 20, 21},                               // mines: gold, iron, coal, granite
}};

std::string textOf(const TextArchive* t, std::size_t i) {
    return t && i < t->strings.size() && t->strings[i] ? *t->strings[i] : std::string();
}

}  // namespace

void ActionWindow::open(const Game& game, int player, NodePos node, float x, float y) {
    open_ = false, tabs_.clear(), sizes_.clear(), buildings_.clear(), choices_.clear();
    tab_ = size_ = 0, hovered_ = -1;
    node_ = node, player_ = player;
    const World& w = game.world();
    if (w.owner(node) != player) {
        // Not the player's land: only the display options.
        tabs_.push_back(Tab::Display);
        frame_ = {x, y, 200, 0};
    dx = dy = movedX_ = movedY_ = 0;
        open_ = true;
        layout();
        return;
    }
    // The size tabs the node takes, with what fits and is allowed on each.
    const BuildQuality q = qualityOf(w.quality(node));
    std::vector<Size> sizes;
    if (q == BuildQuality::Mine) sizes = {Size::Mine};
    else if (q >= BuildQuality::Hut) {
        sizes.push_back(Size::Hut);
        if (q >= BuildQuality::House) sizes.push_back(Size::House);
        if (q >= BuildQuality::Castle) sizes.push_back(Size::Castle);
    }
    for (Size s : sizes) {
        std::vector<int> list;
        for (int t : kBySize[static_cast<std::size_t>(s)])
            if (game.buildingAllowed(player, t) && game.buildingFits(node, t)) list.push_back(t);
        if (!list.empty()) sizes_.push_back(s), buildings_.push_back(std::move(list));
    }
    if (!sizes_.empty()) tabs_.push_back(Tab::Build);
    // A flag on an empty node, or on a geologist's sign (it gives way, as in the game).
    const u16 here = w.object(node);
    shore_ = waterNextTo(w, node);
    if (!game.network().flagAt(node) && flagAllowed(w, node) && (here == 0 || (here & 0xFC00) == 0xD800)) tabs_.push_back(Tab::Flag);
    // The player's flag: a road from it; remove it, unless it is the
    // headquarters'; a geologist or a scout, unless at a finished storehouse.
    flagChoices_.clear();
    if (auto f = game.network().flagAt(node)) {
        const Building* at = nullptr;
        for (const Building& b : game.buildings())
            if (b.used && b.flag == *f) at = &b;
        flagChoices_.push_back(-20);
        if (waterNextTo(w, node)) flagChoices_.push_back(-24);
        if (!at || at->type != kBuildingHeadquarters) flagChoices_.push_back(-21);
        if (!at || buildingType(at->type).category() != 2 || !at->finished) flagChoices_.push_back(-22), flagChoices_.push_back(-23);
        tabs_.push_back(Tab::FlagNode);
    }
    if (!game.network().flagAt(node) && (here & 0xC000) != kObjectBuilding && nodeHasRoad(w, node)) tabs_.push_back(Tab::CutRoad);
    tabs_.push_back(Tab::Display);  // always: the display options
    frame_ = {x, y, 200, 0};
    dx = dy = movedX_ = movedY_ = 0;  // a pop-up where it was asked for
    open_ = true;
    layout();
}

void ActionWindow::openAttack(const Game& game, int player, NodePos target, float x, float y) {
    open_ = false, tabs_.clear(), sizes_.clear(), buildings_.clear(), choices_.clear();
    tab_ = size_ = 0, hovered_ = -1;
    node_ = target, player_ = player, game_ = &game;
    count_ = 1, strong_ = true;
    tabs_ = {Tab::Attack, Tab::Display};
    frame_ = {x, y, 200, 0};
    dx = dy = movedX_ = movedY_ = 0;
    open_ = true;
    layout();
}

void ActionWindow::openRoadEnd(const Game& game, int player, NodePos end, float x, float y) {
    open_ = false, tabs_.clear(), sizes_.clear(), buildings_.clear(), choices_.clear();
    tab_ = size_ = 0, hovered_ = -1;
    node_ = end, player_ = player;
    flagChoices_.clear();
    const World& w = game.world();
    shore_ = waterNextTo(w, end);
    if (w.owner(end) == player && flagAllowed(w, end)) flagChoices_.push_back(-30);
    flagChoices_.push_back(-31);
    tabs_ = {Tab::RoadEnd};
    frame_ = {x, y, 200, 0};
    dx = dy = movedX_ = movedY_ = 0;
    open_ = true;
    layout();
}

int ActionWindow::available() const { return game_ ? game_->attackersAvailable(player_, node_) : 0; }

// The choices of the tab shown, and the window's height for them.
void ActionWindow::layout() {
    choices_.clear();
    float bottom = frame_.y + 65;
    switch (tabs_[tab_]) {
        case Tab::RoadEnd:
            // Buttons in the top row, 36 x 36, as the game has them.
            for (std::size_t k = 0; k < flagChoices_.size(); ++k)
                choices_.push_back({flagChoices_[k], {frame_.x + 10 + 36 * static_cast<float>(k), frame_.y + 20, 36, 36}});
            bottom = frame_.y + 20 + 36;
            break;
        case Tab::Build: {
            const auto& list = buildings_[size_];
            for (std::size_t k = 0; k < list.size(); ++k)
                choices_.push_back({list[k], {frame_.x + 10 + 36 * static_cast<float>(k % 5), frame_.y + 110 + 36 * static_cast<float>(k / 5), 36, 36}});
            bottom = frame_.y + 110 + 36 * static_cast<float>((list.size() + 4) / 5);
            break;
        }
        case Tab::Flag: choices_.push_back({-1, {frame_.x + 10, frame_.y + 65, 180, 36}}), bottom += 36; break;
        case Tab::FlagNode: {
            // Buttons share the row's 180 pixels, as the game lays them out.
            const float bw = 180.0f / static_cast<float>(flagChoices_.size());
            for (std::size_t k = 0; k < flagChoices_.size(); ++k)
                choices_.push_back({flagChoices_[k], {frame_.x + 10 + bw * static_cast<float>(k), frame_.y + 65, bw, 36}});
            bottom += 36;
            break;
        }
        case Tab::CutRoad: choices_.push_back({-2, {frame_.x + 10, frame_.y + 65, 180, 36}}), bottom += 36; break;
        case Tab::Attack: {
            // As the game lays it out (from the tabs' corner): less and more with the
            // number between, strong and weak, the quick counts, attack.
            const float x0 = frame_.x + 10, y0 = frame_.y + 20;
            if (available() == 0) {
                bottom = y0 + 45 + 36;
                break;
            }
            // The game's places (from the window's corner: x0 - 3, y0 - 49).
            choices_.push_back({-6, {x0 + 3, y0 + 49, 24, 32}});
            choices_.push_back({-7, {x0 + 87, y0 + 49, 24, 32}});
            choices_.push_back({-8, {x0 + 115, y0 + 49, 32, 32}});
            choices_.push_back({-9, {x0 + 147, y0 + 49, 32, 32}});
            const int quick = std::min(4, available());
            const float w = static_cast<float>(110 / quick);
            for (int i = 0; i < quick; ++i) choices_.push_back({-10 - i, {x0 + 3 + static_cast<float>(i) * w, y0 + 83, w, 30}});
            choices_.push_back({-14, {x0 + 115, y0 + 83, 64, 32}});
            bottom = y0 + 83 + 32;
            break;
        }
        case Tab::Display:
            for (int k = 0; k < 3; ++k) choices_.push_back({-3 - k, {frame_.x + 10 + 60 * static_cast<float>(k), frame_.y + 65, 60, 36}});
            bottom += 36;
            break;
    }
    // Room for the help line along the bottom (the game's: at h - 31, 14 high).
    frame_.h = bottom - frame_.y + 4 + Ui::kBottomHeight + 18;
    keepOnScreen();
}

void ActionWindow::setScreen(float w, float h) {
    screenW_ = w, screenH_ = h;
    if (open_) keepOnScreen();
}

void ActionWindow::keepOnScreen() {
    if (screenW_ <= 0 || screenH_ <= 0) return;
    const float x = std::max(0.0f, std::min(frame_.x, screenW_ - frame_.w));
    const float y = std::max(0.0f, std::min(frame_.y, screenH_ - frame_.h));
    moveBy(x - frame_.x, y - frame_.y);
}

void ActionWindow::moveBy(float mx, float my) {
    if (mx == 0 && my == 0) return;
    frame_.x += mx, frame_.y += my;
    for (Choice& c : choices_) c.r.x += mx, c.r.y += my;
}

void ActionWindow::hover(float x, float y) {
    hovered_ = -1;
    for (std::size_t i = 0; i < choices_.size(); ++i) {
        const SDL_FRect& r = choices_[i].r;
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) hovered_ = static_cast<int>(i);
    }
}

std::optional<Command> ActionWindow::click(float x, float y, bool* inside) {
    *inside = open_ && x >= frame_.x && x < frame_.x + frame_.w && y >= frame_.y && y < frame_.y + frame_.h;
    if (!*inside) return std::nullopt;
    auto hit = [&](SDL_FRect r) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; };
    if (hit(Ui::closeButton(frame_))) {
        close();
        return std::nullopt;
    }
    for (std::size_t i = 0; i < tabs_.size() && tabs_[tab_] != Tab::RoadEnd; ++i)
        if (hit(tabRect(static_cast<int>(i)))) {
            tab_ = i, layout();
            return std::nullopt;
        }
    if (tabs_[tab_] == Tab::Build)
        for (std::size_t i = 0; i < sizes_.size(); ++i)
            if (hit(sizeRect(static_cast<int>(i)))) {
                size_ = i, layout();
                return std::nullopt;
            }
    hover(x, y);
    if (hovered_ < 0) return std::nullopt;
    const int type = choices_[static_cast<std::size_t>(hovered_)].type;
    close();
    if (type == -1) return Command{cmd::PlaceFlag{player_, node_}};
    if (type == -2) return Command{cmd::RemoveRoad{player_, node_}};
    if (type == -20 || type == -24) {
        display_ = type == -20 ? Display::BuildRoad : Display::BuildWaterWay;
        return std::nullopt;
    }
    if (type == -30 || type == -31) {
        display_ = type == -30 ? Display::FinishRoad : Display::StopRoad;
        return std::nullopt;
    }
    if (type == -21) return Command{cmd::RemoveFlag{player_, node_}};
    if (type == -22) return Command{cmd::SendGeologist{player_, node_}};
    if (type == -23) return Command{cmd::SendScout{player_, node_}};
    if (type <= -6) {  // the attack's choices
        const int n = available();
        if (type == -6 && count_ > 1) --count_;
        else if (type == -7 && count_ < n) ++count_;
        else if (type == -8) strong_ = true;
        else if (type == -9) strong_ = false;
        else if (type >= -13 && type <= -10) {
            // The quick counts: one, all, and between them equal steps.
            const int k = std::min(4, n), i = -10 - type;
            count_ = i == 0 ? 1 : i == k - 1 ? n : (i + 1) * (100 * n / k) / 100;
        }
        else if (type == -14 && n > 0) {
            close();
            return Command{cmd::Attack{player_, node_, std::clamp(count_, 1, n), strong_}};
        }
        open_ = true;  // (the click closed it)
        return std::nullopt;
    }
    if (type <= -3) {
        display_ = type == -3 ? Display::Observe : type == -4 ? Display::Names : Display::Home;
        return std::nullopt;
    }
    return Command{cmd::PlaceBuilding{player_, node_, type}};
}

void ActionWindow::draw(Ui& ui, int nation, const TextArchive* names, const TextArchive* texts) {
    if (!open_) return;
    // Dragged by its title bar (the drag's offset is kept in dx, dy).
    moveBy(dx - movedX_, dy - movedY_);
    movedX_ = dx, movedY_ = dy;
    keepOnScreen();
    ui.window(frame_, textOf(texts, kTitle), this);
    // A row of tabs as the game draws them: the tabs red, the rest of the row
    // filled (IO.DAT 3), a green strip over them and the chosen tab, green, on top.
    auto row = [&](float y, std::size_t count, std::size_t chosen, auto icon, auto tip) {
        auto rect = [&](std::size_t i) { return SDL_FRect{frame_.x + 10 + 36 * static_cast<float>(i), y, 36, 45}; };
        for (std::size_t i = 0; i < count; ++i) ui.button(rect(i), kBackTab), ui.ioIcon(icon(i), rect(i)), ui.tip(rect(i), tip(i));
        const float used = 36 * static_cast<float>(count);
        if (used < 180) ui.button({frame_.x + 10 + used, y, 180 - used, 45}, kBackTab);
        ui.button({frame_.x + 10, y + 32, 180, 13}, kBackTabOn);
        ui.button(rect(chosen), kBackTabOn, true), ui.ioIcon(icon(chosen), rect(chosen));
    };
    if (tabs_[tab_] != Tab::RoadEnd)
    row(frame_.y + 20, tabs_.size(), tab_,
        [&](std::size_t i) {
            switch (tabs_[i]) {
                case Tab::Build: return kTabBuild;
                case Tab::Flag: return kTabFlag;
                case Tab::FlagNode: return kTabFlagNode;
                case Tab::CutRoad: return kTabRoad;
                case Tab::Attack: return kTabAttack;
                default: return kTabDisplay;
            }
        },
        [&](std::size_t i) {
            int t = kTipDisplay;
            switch (tabs_[i]) {
                case Tab::Build: t = kTipBuild; break;
                case Tab::Flag: t = kTipFlag; break;
                case Tab::FlagNode: t = kTipFlagNode; break;
                case Tab::CutRoad: t = kTipRoad; break;
                case Tab::Attack: t = kTipAttackTab; break;
                default: break;
            }
            return textOf(texts, static_cast<std::size_t>(t));
        });
    if (tabs_[tab_] == Tab::Build)
        row(frame_.y + 65, sizes_.size(), size_, [&](std::size_t i) { return kSizeIcon[static_cast<std::size_t>(sizes_[i])]; },
            [&](std::size_t i) { return textOf(texts, static_cast<std::size_t>(kSizeTip[static_cast<std::size_t>(sizes_[i])])); });
    for (const Choice& c : choices_) {
        ui.button(c.r, kBackStone);
        if (c.type == -1 || c.type == -30)
            ui.ioIcon(shore_ ? kLandingFlagButton : kFlagButton, c.r), ui.tip(c.r, textOf(texts, shore_ ? kTipLandingFlag : kTipErect));
        else if (c.type == -24) ui.ioIcon(kWaterWayButton, c.r), ui.tip(c.r, textOf(texts, kTipWaterWay));
        else if (c.type == -2) ui.ioIcon(kCutRoadButton, c.r), ui.tip(c.r, textOf(texts, kTipRoad));
        else if (c.type == -31) ui.ioIcon(kStopRoadButton, c.r), ui.tip(c.r, textOf(texts, kTipStopRoad));
        else if (c.type <= -20) {
            static constexpr int kIcon[4] = {kRoadButton, kRemoveFlagButton, kGeologistButton, kScoutButton};
            static constexpr int kTip[4] = {kTipBuildRoad, kTipFlagNode, kTipGeologist, kTipScout};
            ui.ioIcon(kIcon[-20 - c.type], c.r), ui.tip(c.r, textOf(texts, static_cast<std::size_t>(kTip[-20 - c.type])));
        } else if (c.type <= -6) {
            int icon = kIconAttack, tip = kTipAttack;
            bool on = false;
            switch (c.type) {
                case -6: icon = kIconLess, tip = kTipLess; break;
                case -7: icon = kIconMore, tip = kTipMore; break;
                case -8: icon = kIconStrong, tip = kTipStrong, on = strong_; break;
                case -9: icon = kIconWeak, tip = kTipWeak, on = !strong_; break;
                case -14: break;
                default: icon = kIconCount + (-10 - c.type), tip = kTipCount; break;
            }
            ui.button(c.r, c.type == -14 ? kBackRed : c.type == -8 || c.type == -9 ? kBackRed2 : kBackStone, on);
            ui.ioIcon(icon, c.r), ui.tip(c.r, textOf(texts, static_cast<std::size_t>(tip)));
        } else if (c.type <= -3) {
            static constexpr int kIcon[3] = {kObserveButton, kNamesButton, kHomeButton}, kTip[3] = {kTipObserve, kTipNames, kTipHome};
            ui.ioIcon(kIcon[-3 - c.type], c.r), ui.tip(c.r, textOf(texts, static_cast<std::size_t>(kTip[-3 - c.type])));
        }
        else {
            ui.buildingIcon(nation, buildingType(c.type).gfx(), c.r);
            ui.tip(c.r, textOf(names, static_cast<std::size_t>(50 + c.type)));
        }
    }
    // The help line: what the pointer is over.
    {
        const std::string tip = ui.currentTip();
        ui.text(frame_.x + 11 + (frame_.w - 22 - ui.textWidth(tip, Ui::FontSize::Normal)) / 2, frame_.y + frame_.h - 31 + 2, tip, Ui::FontSize::Normal);
    }
    if (tabs_[tab_] == Tab::Attack) {
        const int n = available();
        const float x0 = frame_.x + 10, y0 = frame_.y + 20;
        if (n == 0) {
            const std::string t = textOf(texts, kTipNone);
            ui.text(x0 + (180 - ui.textWidth(t)) / 2, y0 + 56, t);
        } else {
            count_ = std::clamp(count_, 1, n);
            const std::string t = std::to_string(count_);
            ui.text(x0 + 59 - ui.textWidth(t) / 2, y0 + 59, t);
        }
    }
}

}  // namespace s2
