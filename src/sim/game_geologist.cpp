// SPDX-License-Identifier: GPL-3.0-or-later
// Geologists. See docs/rules/production.md.
#include "sim/game.h"

#include "sim/build_quality.h"

namespace s2 {

namespace {
constexpr int kJobGeologist = 21;
constexpr int kSpots = 15;          // places a geologist examines
constexpr int kWorkAnimation = 3507;
constexpr int kWorkSteps = 32;      // without animations
}  // namespace

// From the nearest storehouse with a geologist (or a helper and a hammer), to
// the flag, along the roads.
void Game::sendGeologist(const cmd::SendGeologist& c) {
    auto flagId = network_.flagAt(c.flag);
    if (!flagId || network_.flag(*flagId)->player != c.player) return;
    u16 storeId = nearestStorehouse(c.player, *flagId, [](const Building& st) {
        return st.stock.people[kJobGeologist] > 0 || (st.stock.people[kJobHelper] > 0 && st.stock.wares[20] > 0);
    });
    if (storeId == kNone) return;
    Building& store = buildings_[storeId];
    Inventory& stock = store.stock;
    if (stock.people[kJobGeologist] <= 0) --stock.people[kJobHelper], --stock.wares[20], ++stock.people[kJobGeologist];
    auto path = figures_.pathBetweenFlags(network_.flag(store.flag)->pos, network_.flag(*flagId)->pos);
    if (!path) return;
    --stock.people[kJobGeologist];
    u16 id = figures_.spawn(c.player, static_cast<FigureJob>(kJobGeologist), FigureState::GoingToWork, network_.flag(store.flag)->pos, *path);
    Figure& f = figures_.at(id);
    f.target = *flagId;
    f.task = 0;
}

// The next place: the game's search (kind 3: within 12 of the flag, up to 20
// candidates, one at random) for a passable node without a sign or object.
void Game::geologistNextSpot(Figure& f) {
    const Flag* flag = network_.flag(static_cast<u16>(f.target));
    std::vector<NodePos> places;
    if (flag) {
        NodePos p = flag->pos;
        for (int i = 1; i <= 12 && places.size() < 20; ++i) {
            p = world_.neighbour(p, Dir::NorthWest);
            for (int d = 0; d < kDirections && places.size() < 20; ++d)
                for (int k = 0; k < i && places.size() < 20; ++k) {
                    p = world_.neighbour(p, static_cast<Dir>(d));
                    if (nodePassable(world_, p) && world_.object(p) == 0) places.push_back(p);
                }
        }
    }
    std::optional<std::vector<Dir>> path;
    if (!places.empty()) {
        f.workPos = places[rng_.below(static_cast<std::uint32_t>(places.size()))];
        path = offRoadPath(f.pos, f.workPos, 60);
    }
    if (!path) {
        f.task = kSpots;  // nowhere to go: home
        f.state = FigureState::Returning;
        auto back = flag ? offRoadPath(f.pos, flag->pos, 60) : std::nullopt;
        figures_.go(f, back ? *back : std::vector<Dir>{});
        return;
    }
    f.state = FigureState::GoingOut;
    figures_.go(f, *path);
}

// The game's rule for what he finds: on a mountain the node's resource (iron,
// gold, coal, granite); elsewhere ground water; else nothing. The sign's size
// is half the amount (at most 2); his player has now found it.
void Game::geologistFinds(Figure& f) {
    NodePos p = f.workPos;
    if (world_.object(p) != 0) return;
    const u8 r = world_.resources(p);
    const u32 mask = terrainMaskAround(world_, p);
    int kind = 5, amount = 0;
    if (mask & terrain_mask::kAllMountain) {
        if ((r & 0xE0) == 0x40 && (r & 7)) {
            static constexpr int kKind[4] = {2, 0, 1, 3};  // coal, iron, gold, granite -> sign kinds
            kind = kKind[(r >> 3) & 3];
            amount = r & 7;
        }
    } else if ((mask & (terrain_mask::kAllBuildable | terrain_mask::kAllDesert)) && (r & 0xE0) == 0x20 && (r & 7)) {
        kind = 4;  // water
        amount = r & 7;
    }
    int size = amount == 0 ? 0 : std::min(2, (amount - 1) >> 1);
    if (kind == 4) size = 0;
    world_.setObject(p, static_cast<u16>(0xD800 | kind << 7 | size << 5 | 12));
    updateBuildQualityNeighbourhood(world_, p);
    if (kind < 5) {
        found_[static_cast<std::size_t>(f.player & 7)][static_cast<std::size_t>(kind)] = true;
        // A letter unless a sign of the same find stands within 4 already.
        bool near = false;
        for (int dy = -4; dy <= 4 && !near; ++dy)
            for (int dx = -4; dx <= 4 && !near; ++dx) {
                const NodePos q = world_.wrap(p.x + dx, p.y + dy);
                const u16 o = world_.object(q);
                near = !(q == p) && world_.distance(p, q) <= 4 && (o & 0xFC00) == 0xD800 && ((o >> 7) & 7) == kind;
            }
        if (!near) post(f.player, Notice::GeologistFound, p, -1, kind);
    }
}

void Game::geologistReady(u16 id, Figure& f) {
    (void)id;
    switch (f.state) {
        case FigureState::GoingToWork: geologistNextSpot(f); return;  // at the flag
        case FigureState::GoingOut:
            f.state = FigureState::Working;
            if (animations_) {
                f.animating = true;
                f.animIndex = static_cast<u16>(kWorkAnimation - 1);
            } else {
                f.workTimer = kWorkSteps;
            }
            return;
        case FigureState::Working: {
            if (f.animating) {
                AnimStep st = advanceAnimation(*animations_, f.animIndex, f.animBack);
                if (st.sound) soundEvents_.push_back({st.sound, f.pos});
                if (!st.ended) return;
                f.animating = false;
            } else if (--f.workTimer > 0) {
                return;
            }
            geologistFinds(f);
            if (++f.task < kSpots) return geologistNextSpot(f);
            f.state = FigureState::Returning;
            const Flag* flag = network_.flag(static_cast<u16>(f.target));
            auto back = flag ? offRoadPath(f.pos, flag->pos, 60) : std::nullopt;
            figures_.go(f, back ? *back : std::vector<Dir>{});
            return;
        }
        case FigureState::Returning: {
            // At the flag again: along the roads to the nearest storehouse.
            const Flag* flag = network_.flag(static_cast<u16>(f.target));
            u16 storeId = flag ? homeFor(f.player, static_cast<u16>(f.target), static_cast<int>(f.job)) : kNone;
            if (storeId == kNone || !flag) {
                f = Figure{};
                return;
            }
            auto path = figures_.pathBetweenFlags(flag->pos, network_.flag(buildings_[storeId].flag)->pos);
            std::vector<Dir> steps = path ? *path : std::vector<Dir>{};
            steps.push_back(Dir::NorthWest);
            f.state = FigureState::GoingHome;
            f.building = storeId;
            figures_.go(f, steps);
            return;
        }
        case FigureState::GoingHome:
            if (f.building < buildings_.size() && isStorehouse(buildings_[f.building])) ++buildings_[f.building].stock.people[kJobGeologist];
            f = Figure{};
            return;
        default: return;
    }
}

// --- scouts ---

namespace {
constexpr int kJobScout = 27;
constexpr int kScoutWait = 20;  // steps at each place (the look-around animation is not decoded)
}  // namespace

// Like a geologist: from the nearest storehouse with a scout (or a helper and
// the scout's tool) to the flag, along the roads.
void Game::sendScout(const cmd::SendScout& c) {
    auto flagId = network_.flagAt(c.flag);
    if (!flagId || network_.flag(*flagId)->player != c.player) return;
    const int tool = jobFigure(0, kJobScout).tool;
    auto canMake = [&](const Inventory& st) {
        return st.people[kJobHelper] > 0 && (tool == 0xFF || (tool < kWareTypes && st.wares[static_cast<std::size_t>(tool)] > 0));
    };
    u16 storeId = nearestStorehouse(c.player, *flagId, [&](const Building& st) { return st.stock.people[kJobScout] > 0 || canMake(st.stock); });
    if (storeId == kNone) return;
    Building& store = buildings_[storeId];
    Inventory& stock = store.stock;
    auto path = figures_.pathBetweenFlags(network_.flag(store.flag)->pos, network_.flag(*flagId)->pos);
    if (!path) return;
    if (stock.people[kJobScout] <= 0) {
        --stock.people[kJobHelper];
        if (tool != 0xFF) --stock.wares[static_cast<std::size_t>(tool)];
        ++stock.people[kJobScout];
    }
    --stock.people[kJobScout];
    u16 id = figures_.spawn(c.player, static_cast<FigureJob>(kJobScout), FigureState::GoingToWork, network_.flag(store.flag)->pos, *path);
    Figure& f = figures_.at(id);
    f.target = *flagId;
    f.building = kNone;
    f.task = 0;
}

// The game's search (kind 4): within 15 of the flag, the first 3 nodes the
// player has not seen, one at random; he walks there off-road, seeing 4 around
// him. With none left (or none he can reach) he goes home.
void Game::scoutNextSpot(Figure& f) {
    const Flag* flag = network_.flag(static_cast<u16>(f.target));
    std::vector<NodePos> places;
    if (flag && f.player < 2) {
        NodePos p = flag->pos;
        for (int i = 1; i <= 15 && places.size() < 3; ++i) {
            p = world_.neighbour(p, Dir::NorthWest);
            for (int d = 0; d < kDirections && places.size() < 3; ++d)
                for (int k = 0; k < i && places.size() < 3; ++k) {
                    p = world_.neighbour(p, static_cast<Dir>(d));
                    if (!world_.seen(p, f.player)) places.push_back(p);
                }
        }
    }
    std::optional<std::vector<Dir>> path;
    if (!places.empty()) {
        f.workPos = places[rng_.below(static_cast<std::uint32_t>(places.size()))];
        path = offRoadPath(f.pos, f.workPos, 60);
    }
    if (!path) {
        f.state = FigureState::Returning;
        auto back = flag ? offRoadPath(f.pos, flag->pos, 60) : std::nullopt;
        figures_.go(f, back ? *back : std::vector<Dir>{});
        return;
    }
    f.state = FigureState::GoingOut;
    figures_.go(f, *path);
}

void Game::scoutReady(Figure& f) {
    switch (f.state) {
        case FigureState::GoingToWork: scoutNextSpot(f); return;  // at the flag
        case FigureState::GoingOut:
            reveal(f.pos, 4, f.player);
            f.state = FigureState::Working;
            f.workTimer = kScoutWait;
            return;
        case FigureState::Working:
            if (--f.workTimer > 0) return;
            scoutNextSpot(f);
            return;
        case FigureState::Returning: {
            const Flag* flag = network_.flag(static_cast<u16>(f.target));
            u16 storeId = flag ? homeFor(f.player, static_cast<u16>(f.target), kJobScout) : kNone;
            if (storeId == kNone || !flag) {
                f = Figure{};
                return;
            }
            auto path = figures_.pathBetweenFlags(flag->pos, network_.flag(buildings_[storeId].flag)->pos);
            std::vector<Dir> steps = path ? *path : std::vector<Dir>{};
            steps.push_back(Dir::NorthWest);
            f.state = FigureState::GoingHome;
            f.building = kNone;
            f.workPos = {buildings_[storeId].pos[0], buildings_[storeId].pos[1]};  // the storehouse he goes into
            figures_.go(f, steps);
            return;
        }
        case FigureState::GoingHome: {
            const u16 o = world_.object(f.workPos);
            if ((o & 0xC000) == kObjectBuilding && (o & 0x3FFF) < buildings_.size() && isStorehouse(buildings_[o & 0x3FFF]))
                ++buildings_[o & 0x3FFF].stock.people[kJobScout];
            f = Figure{};
            return;
        }
        default: return;
    }
}

}  // namespace s2
