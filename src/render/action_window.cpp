// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/action_window.h"

#include "sim/roads.h"

namespace s2 {

namespace {
constexpr int kFlagIcon = 71;   // IO.DAT: a blue flag (the "build flag" button)
constexpr int kButtonBack = 0;  // IO.DAT back_00/01: grey stone
}  // namespace

void ActionWindow::open(const Game& game, int player, NodePos node, float x, float y) {
    entries_.clear();
    node_ = node;
    player_ = player;
    hovered_ = -1;
    const World& w = game.world();
    if (w.owner(node) != player) return;
    std::vector<int> types;
    // A flag on an empty node, or on a geologist's sign (it gives way, as in the game).
    const u16 here = w.object(node);
    if (!game.network().flagAt(node) && flagAllowed(w, node) && (here == 0 || (here & 0xFC00) == 0xD800)) types.push_back(-1);
    for (int t = 0; t < kBuildingTypes; ++t)
        if (t != kBuildingHeadquarters && game.buildingAllowed(player, t) && game.buildingFits(node, t)) types.push_back(t);  // only what the mission allows
    if (types.empty()) return;
    const int rows = (static_cast<int>(types.size()) + kColumns - 1) / kColumns;
    const int cols = std::min(kColumns, static_cast<int>(types.size()));
    float cw = static_cast<float>(cols) * kCellW + kPad * 2, ch = static_cast<float>(rows) * kCellH + kPad * 2;
    frame_ = {x, y, std::max(cw + 2 * Ui::kSideWidth, 160.0f), ch + Ui::kTitleHeight + Ui::kBottomHeight};  // a pop-up where it was asked for: not moved
    for (std::size_t i = 0; i < types.size(); ++i) {
        float cx = frame_.x + Ui::kSideWidth + kPad + static_cast<float>(i % kColumns) * kCellW;
        float cy = frame_.y + Ui::kTitleHeight + kPad + static_cast<float>(i / kColumns) * kCellH;
        entries_.push_back({types[i], {cx, cy, kCellW - 2, kCellH - 2}});
    }
    open_ = true;
}

void ActionWindow::hover(float x, float y) {
    hovered_ = -1;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const SDL_FRect& r = entries_[i].r;
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) hovered_ = static_cast<int>(i);
    }
}

std::optional<Command> ActionWindow::click(float x, float y, bool* inside) {
    *inside = open_ && x >= frame_.x && x < frame_.x + frame_.w && y >= frame_.y && y < frame_.y + frame_.h;
    if (!*inside) return std::nullopt;
    SDL_FRect c = Ui::closeButton(frame_);
    if (x >= c.x && x < c.x + c.w && y >= c.y && y < c.y + c.h) {
        close();
        return std::nullopt;
    }
    hover(x, y);
    if (hovered_ < 0) return std::nullopt;
    int type = entries_[static_cast<std::size_t>(hovered_)].type;
    close();
    if (type < 0) return Command{cmd::PlaceFlag{player_, node_}};
    return Command{cmd::PlaceBuilding{player_, node_, type}};
}

void ActionWindow::draw(Ui& ui, int nation, const TextArchive* names) {
    if (!open_) return;
    std::string title;
    if (hovered_ >= 0 && names) {
        int type = entries_[static_cast<std::size_t>(hovered_)].type;
        std::size_t i = type < 0 ? 0 : static_cast<std::size_t>(50 + type);
        if (type >= 0 && i < names->strings.size() && names->strings[i]) title = *names->strings[i];
    }
    ui.window(frame_, title);
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const Entry& e = entries_[i];
        ui.button(e.r, kButtonBack);
        if (e.type < 0) ui.ioIcon(kFlagIcon, e.r);
        else ui.buildingIcon(nation, buildingType(e.type).gfx(), e.r);
    }
}

}  // namespace s2
