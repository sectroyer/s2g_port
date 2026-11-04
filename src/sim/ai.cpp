// SPDX-License-Identifier: GPL-3.0-or-later
#include "sim/ai.h"

#include "sim/territory.h"

#include <algorithm>

namespace s2 {

namespace {

// What the computer player wants, in order: (building type, how many).
struct Want {
    int type;
    int count;
};
constexpr Want kPlan[] = {
    {0, 1},  {2, 1},  {26, 1}, {0, 2},  {1, 1},  {5, 1},  {25, 2}, {3, 1},  {4, 1},  {30, 1}, {6, 1},
    {10, 1}, {11, 1}, {26, 3}, {0, 3},  {1, 2},  {2, 2},  {9, 1},  {7, 1},  {21, 1}, {20, 1}, {19, 1},
    {12, 1}, {15, 1}, {14, 1}, {17, 1}, {27, 2}, {28, 1}, {26, 6}, {6, 2},  {30, 2}, {11, 2}, {3, 2},
};

int wrapDist(const World& w, NodePos a, NodePos b) {
    int dx = std::abs(a.x - b.x), dy = std::abs(a.y - b.y);
    dx = std::min(dx, w.width() - dx);
    dy = std::min(dy, w.height() - dy);
    return std::max(dx, dy);
}

int countAround(const World& w, NodePos c, int r, u16 mask, u16 value) {
    int n = 0;
    for (int dy = -r; dy <= r; ++dy)
        for (int dx = -r; dx <= r; ++dx)
            if ((w.object(w.wrap(c.x + dx, c.y + dy)) & mask) == value) ++n;
    return n;
}

}  // namespace

void ComputerPlayer::update(Game& game) {
    if ((game.currentTick() + static_cast<std::uint64_t>(player_) * 8) % kThinkPeriod == 0) think(game);
}

void ComputerPlayer::think(Game& game) {
    // Does it still have a headquarters or storehouse?
    bool alive = false;
    int sites = 0;
    std::array<int, kBuildingTypes> have{};
    for (const Building& b : game.buildings()) {
        if (!b.used || b.player != player_) continue;
        alive = alive || (b.finished && buildingType(b.type).category() == 2);
        if (!b.finished) ++sites;
        ++have[static_cast<std::size_t>(b.type)];
    }
    if (!alive) return;
    attack(game);
    if (sites >= kMaxSites) return;
    for (const Want& w : kPlan) {
        if (have[static_cast<std::size_t>(w.type)] >= w.count) continue;
        if (!game.buildingAllowed(player_, w.type)) continue;  // a mission may not allow it yet
        if (build(game, w.type)) return;
        // A military building that cannot be placed should not block the rest.
    }
}

// How good node `p` is for a building of `type` (higher is better; < 0: no).
int ComputerPlayer::score(const Game& game, NodePos p, int type) const {
    const World& w = game.world();
    int s = 0;
    // Distance to the nearest own storehouse: economy wants close, military far.
    int home = 1 << 20;
    for (const Building& b : game.buildings())
        if (b.used && b.player == player_ && buildingType(b.type).category() == 2)
            home = std::min(home, wrapDist(w, p, {b.pos[0], b.pos[1]}));
    const BuildingTypeInfo& info = buildingType(type);
    if (info.military()) {
        // Near the border: some node 3 steps away is not ours.
        bool nearBorder = false;
        for (int dy = -3; dy <= 3 && !nearBorder; dy += 3)
            for (int dx = -3; dx <= 3 && !nearBorder; dx += 3)
                if (w.owner(w.wrap(p.x + dx, p.y + dy)) != player_) nearBorder = true;
        if (!nearBorder) return -1;
        // Keep military buildings apart.
        for (const Building& b : game.buildings())
            if (b.used && b.player == player_ && buildingType(b.type).military() && wrapDist(w, p, {b.pos[0], b.pos[1]}) < 6)
                return -1;
        return 100 + home;
    }
    s = 100 - 4 * home;
    switch (type) {
        case 0: {  // woodcutter: grown trees around
            int trees = countAround(w, p, 5, 0xFC30, 0xC430);
            if (trees < 4) return -1;
            s += 3 * trees;
            break;
        }
        case 1: s += 2 * countAround(w, p, 5, 0xFC00, 0xC400); break;  // forester: near woods
        case 2: {  // quarry: granite around
            int stones = countAround(w, p, 6, 0xFC00, 0xCC00);
            if (stones < 2) return -1;
            s += 8 * stones;
            break;
        }
        case 3: {  // fisher: fish in the water nearby
            int fish = 0;
            for (int dy = -6; dy <= 6; ++dy)
                for (int dx = -6; dx <= 6; ++dx) fish += (w.resources(w.wrap(p.x + dx, p.y + dy)) & 0xE7) == 0x87;
            if (fish < 3) return -1;
            s += fish;
            break;
        }
        case 18: case 19: case 20: case 21: {  // mines: their resource below
            static constexpr u8 kSub[4] = {0x10, 0x08, 0x00, 0x18};
            int units = 0;
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx) {
                    u8 r = w.resources(w.wrap(p.x + dx, p.y + dy));
                    if ((r & 0xE0) == 0x40 && (r & 0x18) == kSub[type - 18]) units += r & 7;
                }
            if (units < 4) return -1;
            s += units;
            break;
        }
        case 30: if ((w.resources(p) & 0xE0) != 0x20) return -1; break;  // well: ground water
        default: break;
    }
    return s;
}

// Places one building of `type` on the best spot that can be reached by road
// from one of the player's flags, and the road to it.
bool ComputerPlayer::build(Game& game, int type) {
    const World& w = game.world();
    const RoadNetwork& net = game.network();
    const BuildingTypeInfo& info = buildingType(type);
    // Enough boards and stones in its storehouses?
    int boards = 0, stones = 0;
    for (const Building& b : game.buildings())
        if (b.used && b.player == player_ && buildingType(b.type).category() == 2)
            boards += b.stock.wares[kWareBoards], stones += b.stock.wares[kWareStones];
    if (boards < info.material(0) || stones < info.material(1)) return false;

    NodePos best{0, 0};
    int bestScore = -1;
    u16 bestFrom = kNone;
    for (int y = 0; y < w.height(); ++y)
        for (int x = 0; x < w.width(); ++x) {
            NodePos p{x, y};
            if (w.owner(p) != player_ || !game.buildingFits(p, type)) continue;
            int s = score(game, p, type);
            if (s <= bestScore) continue;
            // A flag of ours close enough to reach the new flag by road.
            NodePos flagPos = w.neighbour(p, Dir::SouthEast);
            u16 from = kNone;
            int fromDist = 1 << 20;
            for (std::size_t i = 0; i < net.flagCount(); ++i) {
                const Flag* f = net.flag(static_cast<u16>(i));
                if (!f || f->player != player_) continue;
                int d = wrapDist(w, f->pos, flagPos);
                if (d < fromDist && d <= 10) fromDist = d, from = static_cast<u16>(i);
            }
            if (from == kNone) continue;
            if (net.flagAt(flagPos) && *net.flagAt(flagPos) == from) {
                best = p, bestScore = s, bestFrom = kNone;
                continue;
            }
            if (!findRoadRoute(w, net.flag(from)->pos, flagPos, RoadType::Normal)) continue;
            best = p, bestScore = s, bestFrom = from;
        }
    if (bestScore < 0) return false;
    game.submit(cmd::PlaceBuilding{player_, best, type});
    if (bestFrom != kNone)
        game.submit(cmd::BuildRoad{player_, net.flag(bestFrom)->pos, w.neighbour(best, Dir::SouthEast)}, game.currentTick() + 1);
    return true;
}

// Now and then: an enemy military building or headquarters in reach of one of
// its own military buildings, attacked with a few soldiers.
void ComputerPlayer::attack(Game& game) {
    if (game.currentTick() < lastAttack_ + kAttackPeriod) return;
    const World& w = game.world();
    const auto& buildings = game.buildings();
    int spare = 0;
    for (const Building& b : buildings)
        if (b.used && b.player == player_ && buildingType(b.type).military() && b.occupied) {
            int n = 0;
            for (int k : b.soldiers) n += k;
            spare += std::max(0, n - 1);
        }
    if (spare < kAttackSoldiers) return;
    for (const Building& t : buildings) {
        if (!t.used || !t.finished || t.player == player_ || t.player >= 7) continue;
        if (!buildingType(t.type).military() && t.type != kBuildingHeadquarters) continue;
        for (const Building& b : buildings) {
            if (!b.used || b.player != player_ || !buildingType(b.type).military() || !b.occupied) continue;
            if (wrapDist(w, {b.pos[0], b.pos[1]}, {t.pos[0], t.pos[1]}) > Game::kAttackRange) continue;
            game.submit(cmd::Attack{player_, {t.pos[0], t.pos[1]}, kAttackSoldiers});
            lastAttack_ = game.currentTick();
            return;
        }
    }
}

}  // namespace s2
