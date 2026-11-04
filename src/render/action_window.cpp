// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/action_window.h"

#include "sim/build_quality.h"
#include "sim/roads.h"

#include <array>

namespace s2 {

namespace {

// IO.DAT pictures: the tabs (build, erect a flag, dig up a road), the size
// tabs (hut, house, castle, mine) and the big buttons.
constexpr int kTabBuild = 18, kTabFlag = 45, kTabRoad = 19, kTabDisplay = 36;
constexpr int kObserveButton = 108, kNamesButton = 179, kHomeButton = 180;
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
    if (w.owner(node) != player) return;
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
    if (!game.network().flagAt(node) && flagAllowed(w, node) && (here == 0 || (here & 0xFC00) == 0xD800)) tabs_.push_back(Tab::Flag);
    if (!game.network().flagAt(node) && (here & 0xC000) != kObjectBuilding && nodeHasRoad(w, node)) tabs_.push_back(Tab::CutRoad);
    tabs_.push_back(Tab::Display);  // always: the display options
    frame_ = {x, y, 200, 0};  // a pop-up where it was asked for: not moved
    open_ = true;
    layout();
}

// The choices of the tab shown, and the window's height for them.
void ActionWindow::layout() {
    choices_.clear();
    float bottom = frame_.y + 65;
    switch (tabs_[tab_]) {
        case Tab::Build: {
            const auto& list = buildings_[size_];
            for (std::size_t k = 0; k < list.size(); ++k)
                choices_.push_back({list[k], {frame_.x + 10 + 36 * static_cast<float>(k % 5), frame_.y + 110 + 36 * static_cast<float>(k / 5), 36, 36}});
            bottom = frame_.y + 110 + 36 * static_cast<float>((list.size() + 4) / 5);
            break;
        }
        case Tab::Flag: choices_.push_back({-1, {frame_.x + 10, frame_.y + 65, 180, 36}}), bottom += 36; break;
        case Tab::CutRoad: choices_.push_back({-2, {frame_.x + 10, frame_.y + 65, 180, 36}}), bottom += 36; break;
        case Tab::Display:
            for (int k = 0; k < 3; ++k) choices_.push_back({-3 - k, {frame_.x + 10 + 45 * static_cast<float>(k), frame_.y + 65, 45, 36}});
            bottom += 36;
            break;
    }
    frame_.h = bottom - frame_.y + 4 + Ui::kBottomHeight;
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
    for (std::size_t i = 0; i < tabs_.size(); ++i)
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
    if (type <= -3) {
        display_ = type == -3 ? Display::Observe : type == -4 ? Display::Names : Display::Home;
        return std::nullopt;
    }
    return Command{cmd::PlaceBuilding{player_, node_, type}};
}

void ActionWindow::draw(Ui& ui, int nation, const TextArchive* names, const TextArchive* texts) {
    if (!open_) return;
    ui.window(frame_, textOf(texts, kTitle));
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
    row(frame_.y + 20, tabs_.size(), tab_,
        [&](std::size_t i) { return tabs_[i] == Tab::Build ? kTabBuild : tabs_[i] == Tab::Flag ? kTabFlag : tabs_[i] == Tab::CutRoad ? kTabRoad : kTabDisplay; },
        [&](std::size_t i) { return textOf(texts, static_cast<std::size_t>(tabs_[i] == Tab::Build ? kTipBuild : tabs_[i] == Tab::Flag ? kTipFlag : tabs_[i] == Tab::CutRoad ? kTipRoad : kTipDisplay)); });
    if (tabs_[tab_] == Tab::Build)
        row(frame_.y + 65, sizes_.size(), size_, [&](std::size_t i) { return kSizeIcon[static_cast<std::size_t>(sizes_[i])]; },
            [&](std::size_t i) { return textOf(texts, static_cast<std::size_t>(kSizeTip[static_cast<std::size_t>(sizes_[i])])); });
    for (const Choice& c : choices_) {
        ui.button(c.r, kBackStone);
        if (c.type == -1) ui.ioIcon(kFlagButton, c.r), ui.tip(c.r, textOf(texts, kTipErect));
        else if (c.type == -2) ui.ioIcon(kCutRoadButton, c.r), ui.tip(c.r, textOf(texts, kTipRoad));
        else if (c.type <= -3) {
            static constexpr int kIcon[3] = {kObserveButton, kNamesButton, kHomeButton}, kTip[3] = {kTipObserve, kTipNames, kTipHome};
            ui.ioIcon(kIcon[-3 - c.type], c.r), ui.tip(c.r, textOf(texts, static_cast<std::size_t>(kTip[-3 - c.type])));
        }
        else {
            ui.buildingIcon(nation, buildingType(c.type).gfx(), c.r);
            ui.tip(c.r, textOf(names, static_cast<std::size_t>(50 + c.type)));
        }
    }
}

}  // namespace s2
