// SPDX-License-Identifier: GPL-3.0-or-later
// Statistics: the samples behind the statistics window. See
// docs/rules/statistics.md.
#include "sim/game.h"

#include "sim/build_quality.h"

namespace s2 {

namespace {

// The productivity window's building types, in its order.
constexpr std::array<u8, 20> kProductiveTypes = {0, 2, 3, 4, 5, 10, 11, 30, 6, 7, 9, 13, 14, 15, 17, 16, 18, 19, 20, 21};

}  // namespace

void Game::countProduced(int player, int ware) {
    if (player < 0 || player >= 8 || ware < 0 || ware >= kWareTypes) return;
    PlayerStatistics& st = stats_[static_cast<std::size_t>(player)];
    ++st.producedSince[static_cast<std::size_t>(ware)];
    if (ware == 15) ++st.gold;
}

// The game folds the player's buildings of the type (all but construction
// sites, of the types that have a productivity) in the order of its records:
// the first one's productivity, then (each next one's + the value so far) / 2.
int Game::liveTypeProductivity(int player, int type) const {
    const BuildingTypeInfo& info = buildingType(type);
    if ((info.raw[25] | info.raw[26]) == 0) return -1;
    int v = -1;
    for (const Building& b : buildings_)
        if (b.used && b.player == player && b.type == type && b.finished) v = v < 0 ? b.productivity : (b.productivity + v) / 2;
    return v;
}

// Every 400 steps the game keeps each window type's productivity per player
// (0 without buildings); the productivity window and the statistics show it.
void Game::storeTypeProductivity() {
    for (int p = 0; p < 8; ++p)
        for (u8 t : kProductiveTypes)
            typeProductivity_[static_cast<std::size_t>(p)][t] = static_cast<u8>(std::max(0, liveTypeProductivity(p, t)));
}

int Game::typeProductivity(int player, int type) const {
    const BuildingTypeInfo& info = buildingType(type);
    if ((info.raw[25] | info.raw[26]) == 0 || player < 0 || player >= 8 || type < 0 || type >= 32) return -1;
    return typeProductivity_[static_cast<std::size_t>(player)][static_cast<std::size_t>(type)];
}

StatSample Game::currentSample(int player) const {
    StatSample s;
    auto& v = s.value;
    for (int y = 0; y < world_.height(); ++y)
        for (int x = 0; x < world_.width(); ++x)
            if (world_.owner({x, y}) == player) ++v[static_cast<std::size_t>(Stat::Land)];
    u32 people = 0, wares = 0, military = 0;
    for (const Building& b : buildings_) {
        if (!b.used || b.player != player) continue;
        ++v[static_cast<std::size_t>(Stat::Buildings)];
        for (int n : b.stock.wares) wares += static_cast<u32>(n);
        for (int j = 0; j < kJobTypes; ++j) {
            const int n = b.stock.people[static_cast<std::size_t>(j)];
            people += static_cast<u32>(n);
            if (j >= 22 && j <= 26) military += static_cast<u32>(n * (j - 21));
        }
        for (int n : b.inputs) wares += static_cast<u32>(n);
        for (u8 o : b.outputs) wares += o != 0xFF;
        for (std::size_t r = 0; r < b.soldiers.size(); ++r) {
            people += static_cast<u32>(b.soldiers[r]);
            military += static_cast<u32>(b.soldiers[r]) * static_cast<u32>(r + 1);
        }
        if (b.workerHome) ++people;
    }
    for (const Figure& f : figures_.all()) {
        if (!f.used || f.player != player || f.job == FigureJob::Animal) continue;
        ++people;
        const int j = static_cast<int>(f.job);
        if (j >= 22 && j <= 26) military += static_cast<u32>(j - 21);
    }
    for (const Ware& w : wares_) wares += w.used && w.player == player;
    v[static_cast<std::size_t>(Stat::Inhabitants)] = people;
    v[static_cast<std::size_t>(Stat::Merchandise)] = wares;
    v[static_cast<std::size_t>(Stat::Military)] = military;
    const PlayerStatistics& st = stats_[static_cast<std::size_t>(player)];
    v[static_cast<std::size_t>(Stat::Gold)] = st.gold;
    v[static_cast<std::size_t>(Stat::Kills)] = st.kills;
    // The mean over the window's types the player has buildings of (a type
    // without a productivity, the shipyard, counts as 0).
    std::array<int, 32> have{};
    for (const Building& b : buildings_)
        if (b.used && b.player == player && b.finished) ++have[static_cast<std::size_t>(b.type % 32)];
    u32 sum = 0, types = 0;
    for (u8 t : kProductiveTypes)
        if (have[t]) sum += static_cast<u32>(std::max(0, typeProductivity(player, t))), ++types;
    v[static_cast<std::size_t>(Stat::Productivity)] = types ? sum / types : 0;
    return s;
}

// A new sample at `scale` for every player with a building: older samples
// move back one place. The finest scale counts the wares made since its
// last sample; each coarser one adds up the latest four of the finer.
void Game::recordStatistics(int scale) {
    for (int p = 0; p < 8; ++p) {
        bool present = false;
        for (const Building& b : buildings_) present |= b.used && b.player == p;
        if (!present) continue;
        PlayerStatistics& st = stats_[static_cast<std::size_t>(p)];
        if (tick_ == 0 && scale == 0)
            for (const Building& b : buildings_)
                if (b.used && b.player == p) st.gold += static_cast<u32>(b.stock.wares[15]);
        auto& h = st.history[static_cast<std::size_t>(scale)];
        for (std::size_t i = h.size() - 1; i > 0; --i) h[i] = h[i - 1];
        StatSample s = currentSample(p);
        if (scale == 0) {
            for (int w = 0; w < kWareTypes; ++w) {
                auto& n = s.produced[static_cast<std::size_t>(wareGroup(w))];
                n = static_cast<u16>(std::min(0xFFFF, n + st.producedSince[static_cast<std::size_t>(w)]));
            }
            st.producedSince.fill(0);
        } else {
            const auto& finer = st.history[static_cast<std::size_t>(scale - 1)];
            for (std::size_t g = 0; g < s.produced.size(); ++g) {
                u32 n = 0;
                for (std::size_t k = 0; k < 4; ++k) n += finer[k].produced[g];
                s.produced[g] = static_cast<u16>(std::min<u32>(0xFFFF, n));
            }
        }
        h[0] = s;
        auto& n = st.samples[static_cast<std::size_t>(scale)];
        if (n < kStatSamples) ++n;
    }
}

// The objective: three quarters of the land (nodes not all water), or no
// other player with a building left. Player 0 with no building loses.
void Game::checkObjective() {
    std::array<int, 8> buildings{};
    for (const Building& b : buildings_)
        if (b.used) ++buildings[static_cast<std::size_t>(b.player & 7)];
    if (buildings[0] == 0) {
        over_ = true;
        return;
    }
    switch (objective_) {
        case Objective::None: return;
        case Objective::Domination: {
            // The game's rule: the first player none of whose enemies (not
            // its allies) has a building left wins.
            for (int p = 0; p < 7; ++p) {
                if (!buildings[static_cast<std::size_t>(p)]) continue;
                int enemies = 0;
                for (int q = 0; q < 7; ++q)
                    if (q != p && !friends(p, q)) enemies += buildings[static_cast<std::size_t>(q)];
                if (enemies == 0) {
                    winner_ = p, over_ = true;
                    return;
                }
            }
            return;
        }
        case Objective::Headquarters: {
            // The game's world campaign: a player whom no other has a headquarters against wins.
            std::array<int, 8> hqs{};
            for (const Building& b : buildings_)
                if (b.used && b.type == kBuildingHeadquarters) ++hqs[static_cast<std::size_t>(b.player & 7)];
            for (int p = 0; p < 7; ++p) {
                if (!buildings[static_cast<std::size_t>(p)]) continue;
                int others = 0;
                for (int q = 0; q < 7; ++q)
                    if (q != p) others += hqs[static_cast<std::size_t>(q)];
                if (others == 0) {
                    winner_ = p, over_ = true;
                    return;
                }
            }
            return;
        }
        case Objective::ThreeQuarters: {
            // The game's rule: the first player whose land with its allies'
            // is three quarters of all the players' land wins.
            std::array<int, 8> land{};
            int total = 0;
            for (int y = 0; y < world_.height(); ++y)
                for (int x = 0; x < world_.width(); ++x)
                    if (int o = world_.owner({x, y}); o >= 0 && o < 7) ++land[static_cast<std::size_t>(o)], ++total;
            for (int p = 0; p < 7 && total > 0; ++p) {
                if (!buildings[static_cast<std::size_t>(p)]) continue;
                int own = 0;
                for (int q = 0; q < 7; ++q)
                    if (q == p || friends(p, q)) own += land[static_cast<std::size_t>(q)];
                if (100 * own / total >= 75) {
                    winner_ = p, over_ = true;
                    return;
                }
            }
            return;
        }
    }
}

}  // namespace s2
