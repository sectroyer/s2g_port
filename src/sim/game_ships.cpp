// SPDX-License-Identifier: GPL-3.0-or-later
// Ships and harbours. See docs/rules/ships.md.
#include "sim/game.h"

#include "core/exe_tables.h"
#include "sim/build_quality.h"
#include "sim/roads.h"

#include <algorithm>
#include <cstdlib>

namespace s2 {

namespace {

// Weights of the wares and the jobs when a ship chooses which harbours to
// serve (the game's tables, imported).
int shipWareWeight(std::size_t ware) { return exeTableU8(ExeTable::ShipWares, ware); }
int shipJobWeight(std::size_t job) { return exeTableU8(ExeTable::ShipJobs, job); }
constexpr int kShipCapacity = 40;
constexpr int kEdgeSteps = 16;
constexpr int kSoldierFirst = kJobPrivate, kSoldierLast = kJobGeneral;

bool isSoldierJob(int j) { return j >= kSoldierFirst && j <= kSoldierLast; }

}  // namespace

// Seas: connected bodies of nodes whose six triangles are all water.
void Game::computeSeas() {
    const int w = world_.width(), h = world_.height();
    // Land regions: nodes one can walk to from each other.
    landId_.assign(static_cast<std::size_t>(w * h), 0xFF);
    u8 land = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const auto i = static_cast<std::size_t>(y * w + x);
            if (landId_[i] != 0xFF || !nodeHasWalkableTerrain(world_, {x, y}) || land >= 250) continue;
            const u8 id = land++;
            std::vector<NodePos> todo{{x, y}};
            landId_[i] = id;
            while (!todo.empty()) {
                const NodePos p = todo.back();
                todo.pop_back();
                for (int d = 0; d < kDirections; ++d) {
                    const NodePos q = world_.neighbour(p, static_cast<Dir>(d));
                    const auto j = static_cast<std::size_t>(q.y * w + q.x);
                    if (landId_[j] != 0xFF || !nodeHasWalkableTerrain(world_, q) || !landStepPossible(world_, p, static_cast<Dir>(d))) continue;
                    landId_[j] = id;
                    todo.push_back(q);
                }
            }
        }
    seaId_.assign(static_cast<std::size_t>(w * h), 0xFF);
    u8 next = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const auto i = static_cast<std::size_t>(y * w + x);
            if (seaId_[i] != 0xFF || !(terrainMaskAround(world_, {x, y}) & terrain_mask::kAllWater)) continue;
            if (next >= 250) return;
            const u8 id = next++;
            std::vector<NodePos> todo{{x, y}};
            seaId_[i] = id;
            while (!todo.empty()) {
                const NodePos p = todo.back();
                todo.pop_back();
                for (int d = 0; d < kDirections; ++d) {
                    const NodePos q = world_.neighbour(p, static_cast<Dir>(d));
                    const auto j = static_cast<std::size_t>(q.y * w + q.x);
                    if (seaId_[j] != 0xFF || !(terrainMaskAround(world_, q) & terrain_mask::kAllWater)) continue;
                    seaId_[j] = id;
                    todo.push_back(q);
                }
            }
        }
}

u8 Game::landAt(NodePos p) const {
    if (landId_.empty()) return 0xFF;
    const NodePos q = world_.wrap(p.x, p.y);
    return landId_[static_cast<std::size_t>(q.y * world_.width() + q.x)];
}

u8 Game::seaAt(NodePos p) const {
    if (seaId_.empty()) return 0xFF;
    const NodePos q = world_.wrap(p.x, p.y);
    return seaId_[static_cast<std::size_t>(q.y * world_.width() + q.x)];
}

bool Game::harbourSite(NodePos p) const { return (world_.terrainUp(world_.wrap(p.x, p.y)) & 0x40) != 0; }

bool Game::touchesSea(const Harbour& h, u8 sea) const {
    return sea != 0xFF && std::find(h.sea.begin(), h.sea.end(), sea) != h.sea.end();
}

bool Game::shareSea(const Harbour& a, const Harbour& b) const {
    for (u8 s : a.sea)
        if (touchesSea(b, s)) return true;
    return false;
}

// Where a ship lands at a harbour on a sea: the first node around the
// building towards that sea without a flag (the harbour's own flag is one).
std::optional<NodePos> Game::landing(const Harbour& h, u8 sea) const {
    const Building& b = buildings_[h.building];
    const NodePos home{b.pos[0], b.pos[1]};
    std::optional<NodePos> last;
    for (int k = 0; k < kDirections; ++k) {
        if (h.sea[static_cast<std::size_t>(k)] != sea) continue;
        const NodePos p = world_.neighbour(home, static_cast<Dir>((k + 4) % 6));
        last = p;
        if (!network_.flagAt(p)) return p;
    }
    return last;
}

// Harbour records come with finished harbours and go with them.
void Game::updateHarbours() {
    for (std::size_t i = 0; i < harbours_.size(); ++i) {
        Harbour& h = harbours_[i];
        if (!h.used) continue;
        Building* b = h.building < buildings_.size() ? &buildings_[h.building] : nullptr;
        if (b && b->used && b->finished && b->type == 23 && b->harbour == i && b->player == h.player) continue;
        // Gone (or taken): ships sailing there stop and look for another harbour.
        for (Ship& s : ships_)
            if (s.used && s.harbour == i && s.mode == Ship::Mode::Trade) s.harbour = kNone, s.sailing = false, s.route.clear();
        for (WareRequest& r : requests_) {
            if (r.harbour == i) r.harbour = kNone;
            if (r.origin == i) r.origin = kNone;
        }
        for (PersonRequest& r : personRequests_)
            if (r.origin == i) r.origin = kNone;
        if (b && b->harbour == i) b->harbour = kNone;
        h = Harbour{};
    }
    // The island's demand: the requests waiting at each harbour. What was sent
    // for and is no longer wanted is forgotten (and its requests dropped).
    for (Harbour& h : harbours_) h.demandW.fill(0);
    for (const WareRequest& r : requests_)
        if (r.used && !r.person() && r.harbour < harbours_.size() && harbours_[r.harbour].used) ++harbours_[r.harbour].demandW[r.ware];
    for (Harbour& h : harbours_)
        for (std::size_t k = 0; k < kWareTypes; ++k) h.forwardedW[k] = std::min(h.forwardedW[k], h.demandW[k]);
    for (Harbour& h : harbours_)
        for (std::size_t k = 0; k < kJobTypes; ++k) h.forwardedP[k] = std::min(h.forwardedP[k], h.demandP[k]);
    for (WareRequest& r : requests_)
        if (r.used && !r.person() && r.origin != kNone && harbours_[r.origin].demandW[r.ware] == 0) r.used = false;
    std::erase_if(personRequests_, [&](const PersonRequest& r) { return r.origin != kNone && harbours_[r.origin].demandP[r.job] == 0; });
    for (std::size_t bi = 0; bi < buildings_.size(); ++bi) {
        Building& b = buildings_[bi];
        if (!b.used || !b.finished || b.type != 23 || b.harbour != kNone) continue;
        Harbour h;
        h.used = true;
        h.building = static_cast<u16>(bi);
        h.player = b.player;
        const NodePos home{b.pos[0], b.pos[1]};
        for (int k = 0; k < kDirections; ++k) {
            const NodePos p = world_.neighbour(home, static_cast<Dir>((k + 4) % 6));
            for (int d = 0; d < kDirections; ++d) {
                const u8 s = seaAt(world_.neighbour(p, static_cast<Dir>(d)));
                if (s != 0xFF) h.sea[static_cast<std::size_t>(k)] = s;
            }
        }
        std::size_t slot = harbours_.size();
        for (std::size_t i = 0; i < harbours_.size(); ++i)
            if (!harbours_[i].used) {
                slot = i;
                break;
            }
        if (slot == harbours_.size()) harbours_.push_back(h);
        else harbours_[slot] = h;
        b.harbour = static_cast<u16>(slot);
        for (WareRequest& r : requests_)
            if (r.harbour == kNoHarbour) r.harbour = kNone;  // look again
    }
}

// The cheapest finished harbour by road from a flag, or kNone.
u16 Game::harbourFrom(int player, u16 flag) const {
    const u16 b = nearestStorehouse(player, flag, [](const Building& st) { return st.type == 23 && st.harbour != kNone; });
    return b == kNone ? kNone : buildings_[b].harbour;
}

void Game::notePersonOverseas(int player, u16 flag, int job) {
    if (harbours_.empty() || job < 0 || job >= kJobTypes) return;
    const u16 h = harbourFrom(player, flag);
    if (h == kNone || buildings_[harbours_[h].building].flag == flag) return;  // the harbour's own requests do not count
    Harbour& hr = harbours_[h];
    if (isSoldierJob(job))
        for (int j = kSoldierFirst; j <= kSoldierLast; ++j) ++hr.demandP[static_cast<std::size_t>(j)];
    else
        ++hr.demandP[static_cast<std::size_t>(job)];
}

// Every 100 steps: a harbour sends for what its island waits for when no
// other harbour on its seas has it in stock. The request is the harbour's own
// and, failing, moves on from harbour to harbour until an island has it; it
// is then carried by road into that harbour, where ships find it. The
// waiting age grows.
void Game::harbourRound() {
    updateHarbours();
    std::array<int, 8> count{};
    for (const Harbour& h : harbours_)
        if (h.used) ++count[static_cast<std::size_t>(h.player & 7)];
    for (std::size_t i = 0; i < harbours_.size(); ++i) {
        Harbour& h = harbours_[i];
        if (!h.used || count[static_cast<std::size_t>(h.player & 7)] < 2) continue;
        auto have = [&](bool ware, std::size_t k) {
            for (std::size_t j = 0; j < harbours_.size(); ++j) {
                const Harbour& o = harbours_[j];
                if (j == i || !o.used || o.player != h.player || !shareSea(h, o)) continue;
                const Inventory& st = buildings_[o.building].stock;
                if ((ware ? st.wares[k] : st.people[k]) > 0) return true;
            }
            return false;
        };
        for (std::size_t k = 0; k < kWareTypes; ++k)
            if (h.demandW[k] > h.forwardedW[k] && !have(true, k)) {
                ++h.forwardedW[k];
                WareRequest r{h.building, static_cast<u8>(k), 0};
                r.origin = static_cast<u16>(i);
                putRequest(r);
            }
        for (std::size_t k = 0; k < kJobTypes; ++k)
            if (h.demandP[k] > h.forwardedP[k] && !have(false, k)) {
                ++h.forwardedP[k];
                personRequests_.push_back({h.building, static_cast<u8>(k), static_cast<u16>(i)});
            }
    }
    for (Harbour& h : harbours_)
        if (h.used) h.age = std::min(250, h.age + 1);
}

// The next harbour after `i` (in record order) of the same player that
// shares a sea with it, as a building, or i's own.
u16 Game::nextHarbour(u16 i) const {
    const Harbour& h = harbours_[i];
    for (std::size_t k = 1; k <= harbours_.size(); ++k) {
        const Harbour& o = harbours_[(i + k) % harbours_.size()];
        if (o.used && o.player == h.player && &o != &h && shareSea(h, o)) return o.building;
    }
    return h.building;
}

// --- ships ---

std::size_t Game::createShip(int player, NodePos at) {
    Ship s;
    s.used = true;
    s.player = player;
    s.pos = s.from = world_.wrap(at.x, at.y);
    s.sea = seaAt(s.pos);
    for (int d = 0; d < kDirections && s.sea == 0xFF; ++d) s.sea = seaAt(world_.neighbour(s.pos, static_cast<Dir>((d + 4) % 6)));
    s.number = ++shipsBuilt_[static_cast<std::size_t>(player & 7)];
    for (std::size_t i = 0; i < ships_.size(); ++i)
        if (!ships_[i].used) {
            ships_[i] = s;
            return i;
        }
    ships_.push_back(s);
    return ships_.size() - 1;
}

// A shortest way over the ship's sea (only the start and the end may be off it).
bool Game::planSea(Ship& s, NodePos to) {
    to = world_.wrap(to.x, to.y);
    s.route.clear();
    if (to == s.pos) return true;
    const int w = world_.width();
    std::vector<int> dist(static_cast<std::size_t>(w * world_.height()), -1);
    auto at = [&](NodePos p) -> int& { return dist[static_cast<std::size_t>(p.y * w + p.x)]; };
    std::vector<NodePos> frontier{to};
    at(to) = 0;
    bool found = false;
    for (int depth = 1; depth < 250 && !frontier.empty() && !found; ++depth) {
        std::vector<NodePos> next;
        for (NodePos p : frontier)
            for (int d = 0; d < kDirections; ++d) {
                const NodePos q = world_.neighbour(p, static_cast<Dir>(d));
                if (at(q) >= 0) continue;
                if (q == s.pos) {
                    at(q) = depth;
                    found = true;
                    break;
                }
                if (seaAt(q) != s.sea) continue;
                at(q) = depth;
                next.push_back(q);
                if (next.size() > 1000) return false;
            }
        frontier = std::move(next);
    }
    if (!found) return false;
    // From the ship towards the target, a neighbour one closer each step (random among equals).
    NodePos p = s.pos;
    for (int guard = 0; guard < 300 && !(p == to); ++guard) {
        std::vector<int> options;
        for (int d = 0; d < kDirections; ++d) {
            const NodePos q = world_.neighbour(p, static_cast<Dir>(d));
            if (at(q) == at(p) - 1) options.push_back(d);
        }
        if (options.empty()) return false;
        const int d = options[rng_.below(static_cast<std::uint32_t>(options.size()))];
        s.route.push_back(static_cast<u8>(d));
        p = world_.neighbour(p, static_cast<Dir>(d));
    }
    return true;
}

void Game::unloadShip(Ship& s, Harbour& h) {
    Inventory& stock = buildings_[h.building].stock;
    for (std::size_t k = 0; k < s.wares.size(); ++k) stock.wares[k] += s.wares[k], s.wares[k] = 0;
    for (std::size_t j = 0; j < s.people.size(); ++j) stock.people[j] += s.people[j], s.people[j] = 0;
}

// Load at `src` for `dst`: at most 40 in all; src keeps what its own island
// waits for; wares by dst's share of all the player's harbours' demand.
void Game::loadShip(Ship& s, u16 srcIndex, u16 dstIndex) {
    Harbour& src = harbours_[srcIndex];
    Harbour& dst = harbours_[dstIndex];
    src.age = dst.age = 0;
    Inventory& S = buildings_[src.building].stock;
    int loaded = 0;
    for (int k = 0; k < kWareTypes; ++k) {
        const auto ku = static_cast<std::size_t>(k);
        int total = 0;
        for (const Harbour& o : harbours_)
            if (o.used && o.player == dst.player) total += o.demandW[ku];
        int n = total ? S.wares[ku] * dst.demandW[ku] / total : 0;
        if (S.wares[ku] - n < src.demandW[ku]) n = std::max(0, S.wares[ku] - src.demandW[ku]);
        n = std::min(n, kShipCapacity - loaded);
        if (n <= 0) continue;
        s.wares[ku] = static_cast<u16>(s.wares[ku] + n);
        S.wares[ku] -= n;
        loaded += n;
    }
    for (int j = 0; j < kJobTypes; ++j) {
        const auto ju = static_cast<std::size_t>(j);
        int n = std::min(S.people[ju], static_cast<int>(dst.demandP[ju]));
        if (S.people[ju] - n < src.demandP[ju]) n = std::max(0, S.people[ju] - src.demandP[ju]);
        if (n <= 0 || loaded + n > kShipCapacity) continue;
        s.people[ju] = static_cast<u16>(s.people[ju] + n);
        S.people[ju] -= n;
        loaded += n;
    }
}

bool Game::expeditionReady(const Harbour& h) const { return h.expedition && h.boards >= 4 && h.stones >= 6 && h.builder; }

// Which harbours a ship at `c` serves next (the game's score: what one has
// and the other waits for, by the weights, plus the waiting age, plus 1000 for
// a ready expedition). The destination when the best pair starts at c, else
// where to fetch from; kNone when there is nothing to do.
u16 Game::shipJob(u16 c, u8 sea) const {
    int best = 0;
    u16 res = kNone;
    const int player = harbours_[c].player;
    for (std::size_t i = 0; i < harbours_.size(); ++i) {
        const Harbour& hi = harbours_[i];
        if (!hi.used || hi.player != player || !touchesSea(hi, sea)) continue;
        if (expeditionReady(hi) && best < 1000) best = 1000, res = static_cast<u16>(i);
        const Inventory& Si = buildings_[hi.building].stock;
        for (std::size_t j = 0; j < harbours_.size(); ++j) {
            const Harbour& hj = harbours_[j];
            if (j == i || !hj.used || hj.player != player || !touchesSea(hj, sea)) continue;
            const Inventory& Sj = buildings_[hj.building].stock;
            int sc = 0;
            for (int k = 0; k < kWareTypes; ++k) {
                const auto ku = static_cast<std::size_t>(k);
                sc += shipWareWeight(ku) * (std::min<int>(Si.wares[ku], hj.demandW[ku]) + std::min<int>(Sj.wares[ku], hi.demandW[ku]));
            }
            for (int l = 0; l < kJobTypes; ++l) {
                const auto lu = static_cast<std::size_t>(l);
                sc += shipJobWeight(lu) * (std::min<int>(Si.people[lu], hj.demandP[lu]) + std::min<int>(Sj.people[lu], hi.demandP[lu]));
            }
            if (sc) sc += hj.age;
            if (expeditionReady(hj)) sc += 1000;
            if (sc > best) best = sc, res = static_cast<u16>(i == c ? j : i);
        }
    }
    return res;
}

// At its harbour: unload, maybe take an expedition on board, then the next job.
void Game::shipArrived(std::size_t si) {
    Ship& s = ships_[si];
    if (s.harbour >= harbours_.size() || !harbours_[s.harbour].used) {
        s.harbour = kNone;
        return;
    }
    Harbour& h = harbours_[s.harbour];
    unloadShip(s, h);
    if (expeditionReady(h) && startExpedition(si)) return;
    const u16 d = shipJob(s.harbour, s.sea);
    if (d == kNone || d == s.harbour) {
        // Nothing to do: make room at the landing, a free sea node nearby.
        std::vector<NodePos> free;
        for (int dy = -10; dy <= 10 && free.size() < 6; ++dy)
            for (int dx = -10; dx <= 10 && free.size() < 6; ++dx) {
                const NodePos q = world_.wrap(s.pos.x + dx, s.pos.y + dy);
                if (seaAt(q) != s.sea || world_.distance(q, s.pos) > 10) continue;
                bool taken = false;
                for (const Ship& o : ships_) taken |= o.used && &o != &s && o.pos == q;
                if (!taken) free.push_back(q);
            }
        if (free.empty()) return;
        const NodePos t = free[rng_.below(static_cast<std::uint32_t>(free.size()))];
        if (planSea(s, t)) s.mode = Ship::Mode::MakeRoom, s.target = t, s.sailing = true;
        return;
    }
    loadShip(s, s.harbour, d);
    s.harbour = d;
    if (auto l = landing(harbours_[d], s.sea); l && planSea(s, *l)) s.sailing = true;
}

// Every step: a ship sails its edge (16 steps), or decides at a node.
void Game::shipsStep() {
    for (std::size_t si = 0; si < ships_.size(); ++si) {
        Ship& s = ships_[si];
        if (!s.used) continue;
        if (s.edgeLeft > 0) {
            --s.edgeLeft;
            continue;
        }
        if (!s.sailing) {
            if (s.mode == Ship::Mode::Expedition) continue;  // waits for the player
            if (s.mode == Ship::Mode::MakeRoom) {
                s.mode = Ship::Mode::Trade;
                continue;
            }
            if (s.harbour == kNone || s.harbour >= harbours_.size() || !harbours_[s.harbour].used) {
                // Look for a harbour on its sea every 120 steps.
                if (tick_ % 120 != 0) continue;
                u16 h = kNone;
                for (std::size_t i = 0; i < harbours_.size() && h == kNone; ++i)
                    if (harbours_[i].used && harbours_[i].player == s.player && touchesSea(harbours_[i], s.sea)) h = static_cast<u16>(i);
                if (h == kNone) continue;
                auto l = landing(harbours_[h], s.sea);
                if (!l) continue;
                s.harbour = h;
                if (s.pos == *l) shipArrived(si);
                else if (planSea(s, *l)) s.sailing = true;
                else s.harbour = kNone;
                continue;
            }
            if ((tick_ + si) % 30 != 0) continue;
            if (shipJob(s.harbour, s.sea) == kNone) continue;
            auto l = landing(harbours_[s.harbour], s.sea);
            if (!l) continue;
            if (s.pos == *l) shipArrived(si);
            else if (planSea(s, *l)) s.sailing = true;
            continue;
        }
        if (s.route.empty()) {
            s.sailing = false;
            if (s.mode == Ship::Mode::Trade) shipArrived(si);
            else if (s.mode == Ship::Mode::Expedition) expeditionArrived(si);
            continue;
        }
        const int d = s.route.front();
        s.route.erase(s.route.begin());
        s.from = s.pos;
        s.pos = world_.neighbour(s.pos, static_cast<Dir>(d));
        s.dir = d;
        s.edgeLeft = kEdgeSteps - 1;
        if (s.player < 2) reveal(s.pos, 3, s.player);
    }
}

// --- expeditions ---

// A harbour gathers 4 boards, 6 stones and a builder; what its stock lacks
// it sends for like a construction site.
void Game::prepareExpedition(const cmd::PrepareExpedition& c) {
    const u16 obj = world_.object(world_.wrap(c.pos.x, c.pos.y));
    if ((obj & 0xC000) != kObjectBuilding) return;
    const u16 bi = static_cast<u16>(obj & 0x3FFF);
    if (bi >= buildings_.size()) return;
    Building& b = buildings_[bi];
    if (!b.used || b.player != c.player || b.harbour >= harbours_.size()) return;
    Harbour& h = harbours_[b.harbour];
    if (h.expedition) return;  // one is being prepared already
    h.expedition = true;
    h.boards = h.stones = 0;
    h.builder = false;
    fillExpeditions();
    for (int n = h.boards; n < 4; ++n) addRequest(bi, kWareBoards);
    for (int n = h.stones; n < 6; ++n) addRequest(bi, kWareStones);
    if (!h.builder) personRequests_.push_back({bi, static_cast<u8>(kJobBuilder), kNone});
}

// Every 16 steps: an expedition takes what it still needs from its harbour's stock.
void Game::fillExpeditions() {
    for (Harbour& h : harbours_) {
        if (!h.used || !h.expedition) continue;
        Inventory& st = buildings_[h.building].stock;
        while (h.boards < 4 && st.wares[kWareBoards] > 0) --st.wares[kWareBoards], ++h.boards;
        while (h.stones < 6 && st.wares[kWareStones] > 0) --st.wares[kWareStones], ++h.stones;
        if (!h.builder && st.people[kJobBuilder] > 0) --st.people[kJobBuilder], h.builder = true;
    }
}

// The ways of an expedition ship, as the game walks them: one cursor goes
// round rings 3..129 around the ship (each started one step north-west of the
// last), side k of a ring being way k. Each node is looked at before the step
// along the side. A harbour site that is nobody's, takes a castle and has a
// node of the ship's sea on its ring 2 (the first found going round, on side
// m) makes the site's neighbour that way (m + 4) the way's target; a later
// site on the same side replaces it, and a way with a target is passed over
// on later rings. After a find the cursor is left one step beside the site
// (towards m + 4, then m + 3), which shifts what comes after, as in the game.
// Nodes across the map's edge are not looked at.
std::array<std::optional<NodePos>, 6> Game::expeditionSites(const Ship& s) const {
    std::array<std::optional<NodePos>, 6> found{};
    // The game's cursor wraps round the map but notes each crossing of an
    // edge (x and y apart); while it is across an edge it looks at nothing.
    NodePos c = s.pos;
    bool acrossX = false, acrossY = false;
    auto step = [&](int d) {
        const NodePos q = world_.neighbour(c, static_cast<Dir>(d % kDirections));
        if (std::abs(q.x - c.x) > 1) acrossX = !acrossX;
        if (std::abs(q.y - c.y) > 1) acrossY = !acrossY;
        c = q;
    };
    step(4), step(4);
    for (int r = 3; r < 130; ++r) {
        step(4);
        for (int k = 0; k < kDirections; ++k) {
            const auto ku = static_cast<std::size_t>(k);
            if (found[ku]) {
                for (int i = 0; i < r; ++i) step(k);
                continue;
            }
            for (int i = 0; i < r; ++i) {
                if (!acrossX && !acrossY && harbourSite(c) && qualityOf(world_.quality(c)) == BuildQuality::Castle && world_.owner(c) == 7) {
                    step(4), step(4);
                    int side = -1;
                    for (int m = 0; m < kDirections; ++m)
                        for (int n = 0; n < 2; ++n) {
                            if (side < 0 && seaAt(c) == s.sea) side = m;
                            step(m);
                        }
                    step(1), step(1);
                    if (side >= 0) {
                        step(side + 4);
                        found[ku] = c;
                        step(side + 3);
                    }
                }
                step(k);
            }
        }
    }
    return found;
}

std::array<bool, 6> Game::expeditionWays(const Ship& s) const { return s.sectors; }

bool Game::expeditionCanFound(const Ship& s) const { return s.canFound; }

bool Game::startExpedition(std::size_t si) {
    Ship& s = ships_[si];
    Harbour& h = harbours_[s.harbour];
    const auto sites = expeditionSites(s);
    bool any = false;
    for (std::size_t k = 0; k < sites.size(); ++k) s.sectors[k] = sites[k].has_value(), any |= sites[k].has_value();
    if (!any) {
        // Nowhere to go: the expedition is called off, its things go back into the stock.
        Inventory& st = buildings_[h.building].stock;
        st.wares[kWareBoards] += h.boards, st.wares[kWareStones] += h.stones;
        if (h.builder) ++st.people[kJobBuilder];
        h.expedition = false, h.boards = h.stones = 0, h.builder = false;
        return false;
    }
    s.wares[kWareBoards] = static_cast<u16>(s.wares[kWareBoards] + h.boards);
    s.wares[kWareStones] = static_cast<u16>(s.wares[kWareStones] + h.stones);
    ++s.people[kJobBuilder];
    h.expedition = false, h.boards = h.stones = 0, h.builder = false;
    s.mode = Ship::Mode::Expedition;
    s.canFound = false;
    post(s.player, Notice::ExpeditionReady, s.pos, -1, static_cast<int>(si));
    return true;
}

void Game::expeditionArrived(std::size_t si) {
    Ship& s = ships_[si];
    if (s.player < 2) reveal(s.pos, 6, s.player);
    const auto sites = expeditionSites(s);
    for (std::size_t k = 0; k < sites.size(); ++k) s.sectors[k] = sites[k].has_value();
    // A colony may be founded when the ship lies at nobody's land next to a free harbour site.
    s.canFound = false;
    if (world_.owner(s.pos) == 7)
        for (int d = 0; d < kDirections && !s.canFound; ++d) {
            const NodePos q = world_.neighbour(s.pos, static_cast<Dir>(d));
            if (harbourSite(q)) s.canFound = world_.owner(q) == 7 && qualityOf(world_.quality(q)) == BuildQuality::Castle;
        }
    post(s.player, Notice::ExpeditionLanded, s.pos, -1, static_cast<int>(si));
}

void Game::steerShip(const cmd::ShipCommand& c) {
    if (c.ship < 0 || static_cast<std::size_t>(c.ship) >= ships_.size()) return;
    Ship& s = ships_[static_cast<std::size_t>(c.ship)];
    if (!s.used || s.player != c.player || s.mode != Ship::Mode::Expedition || s.sailing) return;
    if (c.action >= 0 && c.action < 6) {
        const auto sites = expeditionSites(s);
        const auto& t = sites[static_cast<std::size_t>(c.action)];
        if (t && planSea(s, *t)) s.target = *t, s.sailing = true;
    } else if (c.action == cmd::ShipCommand::kFound) {
        foundColony(s);
    } else if (c.action == cmd::ShipCommand::kCancel) {
        // Back to the next harbour, where the cargo is unloaded.
        s.mode = Ship::Mode::Trade, s.harbour = kNone;
    }
}

// A colony: the harbour site next to the ship becomes the player's, with a
// harbour construction site holding the ship's boards and stones and its builder.
void Game::foundColony(Ship& s) {
    if (!s.canFound) return;
    for (int d = 0; d < kDirections; ++d) {
        const NodePos site = world_.neighbour(s.pos, static_cast<Dir>(d));
        if (!harbourSite(site)) continue;
        if (world_.owner(site) != 7 || qualityOf(world_.quality(site)) != BuildQuality::Castle) return;
        // The site claims the land around it while it is built (see updateTerritory).
        world_.setOwner(site, static_cast<u8>(s.player));
        for (int k = 0; k < kDirections; ++k)
            if (world_.owner(world_.neighbour(site, static_cast<Dir>(k))) == 7) world_.setOwner(world_.neighbour(site, static_cast<Dir>(k)), static_cast<u8>(s.player));
        updateBuildQualityAll(world_);
        auto id = addBuilding(s.player, site, 23, false);
        if (!id) return;
        updateTerritory();
        resolveLandLoss();
        Building& b = buildings_[*id];
        const BuildingTypeInfo& info = buildingType(23);
        b.delivered[0] = std::min<int>(s.wares[kWareBoards], info.material(0));
        b.delivered[1] = std::min<int>(s.wares[kWareStones], info.material(1));
        b.ordered = b.delivered;
        s.wares[kWareBoards] = static_cast<u16>(s.wares[kWareBoards] - b.delivered[0]);
        s.wares[kWareStones] = static_cast<u16>(s.wares[kWareStones] - b.delivered[1]);
        // The builder goes ashore at once and starts.
        if (s.people[kJobBuilder]) --s.people[kJobBuilder];
        const NodePos flag = world_.neighbour(site, Dir::SouthEast);
        b.builder = figures_.spawn(s.player, FigureJob::Builder, FigureState::GoingToSite, flag, std::vector<Dir>{Dir::NorthWest});
        figures_.at(b.builder).building = *id;
        for (int k = 0; k < 2; ++k)
            for (int n = b.ordered[static_cast<std::size_t>(k)]; n < info.material(k); ++n) {
                addRequest(*id, k == 0 ? kWareBoards : kWareStones);
                ++b.ordered[static_cast<std::size_t>(k)];
            }
        if (s.player < 2) reveal(site, 6, s.player);
        s.mode = Ship::Mode::Trade;
        s.harbour = kNone;
        s.canFound = false;
        return;
    }
}

}  // namespace s2
