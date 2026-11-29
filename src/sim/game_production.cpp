// SPDX-License-Identifier: GPL-3.0-or-later
// Workers and production. See docs/rules/production.md.
#include "sim/game.h"

#include "core/exe_tables.h"
#include "sim/animals.h"
#include "sim/build_quality.h"

#include <algorithm>
#include <unordered_map>

namespace s2 {

namespace {

constexpr u16 kTreeTypeMask = 0xFC00, kTreeType = 0xC400;
constexpr u8 kTreeFalling = 0x08;

int treeSpecies(u16 obj) { return ((obj >> 8) & 3) << 2 | (obj & 0xFF) >> 6; }
int treeStage(u16 obj) { return (obj >> 4) & 3; }

// Species that can be felled (the game's tree-species table, byte 0).
bool fellable(int species) { return species != 5 && species <= 8; }

// Species the forester plants (byte 1 of that table).
constexpr int kPlantedSpecies[] = {0, 1, 2, 6, 7, 8};

u16 treeObject(int species, int stage) {
    return static_cast<u16>(((kTreeType >> 8) | (species >> 2)) << 8 | (species & 3) << 6 | stage << 4);
}

// The game's work-place search: rings of growing radius around `centre`, each
// started one step north-west of the previous ring's start and walked
// east, south-east, south-west, west, north-west, north-east.
template <typename Pred>
std::vector<NodePos> spiralSearch(const World& w, NodePos centre, int radius, int maxCount, Pred pred,
                                  bool withCentre = false) {
    std::vector<NodePos> found;
    NodePos p = centre;
    if (withCentre && pred(p)) {
        found.push_back(p);
        if (static_cast<int>(found.size()) >= maxCount) return found;
    }
    for (int i = 1; i <= radius; ++i) {
        p = w.neighbour(p, Dir::NorthWest);
        for (int d = 0; d < kDirections; ++d)
            for (int k = 0; k < i; ++k) {
                p = w.neighbour(p, static_cast<Dir>(d));
                if (!pred(p)) continue;
                found.push_back(p);
                if (static_cast<int>(found.size()) >= maxCount) return found;
            }
    }
    return found;
}

}  // namespace

std::optional<std::vector<Dir>> Game::offRoadPath(NodePos from, NodePos to, int maxSteps, const std::function<bool(NodePos)>& avoid) const {
    from = world_.wrap(from.x, from.y);
    to = world_.wrap(to.x, to.y);
    if (from == to) return std::vector<Dir>{};
    const int n = world_.width() * world_.height();
    std::vector<int> prev(static_cast<std::size_t>(n), -1);
    std::vector<int> depth(static_cast<std::size_t>(n), -1);
    auto idx = [&](NodePos p) { return p.y * world_.width() + p.x; };
    std::vector<NodePos> queue{from};
    depth[static_cast<std::size_t>(idx(from))] = 0;
    for (std::size_t qi = 0; qi < queue.size(); ++qi) {
        NodePos p = queue[qi];
        int dp = depth[static_cast<std::size_t>(idx(p))];
        if (dp >= maxSteps) continue;
        for (int d = 0; d < kDirections; ++d) {
            NodePos q = world_.neighbour(p, static_cast<Dir>(d));
            auto qi2 = static_cast<std::size_t>(idx(q));
            if (depth[qi2] >= 0) continue;
            // Walkable: quality bit 0x10 clear; the target may be anything.
            if (!(q == to) && (!nodePassable(world_, q) || (avoid && avoid(q)))) continue;
            depth[qi2] = dp + 1;
            prev[qi2] = d;
            if (q == to) {
                std::vector<Dir> steps;
                for (NodePos c = to; !(c == from);) {
                    auto dir = static_cast<Dir>(prev[static_cast<std::size_t>(idx(c))]);
                    steps.push_back(dir);
                    c = world_.neighbour(c, static_cast<Dir>((static_cast<int>(dir) + 3) % kDirections));
                }
                std::reverse(steps.begin(), steps.end());
                return steps;
            }
            queue.push_back(q);
        }
    }
    return std::nullopt;
}

// Like the game's world sweep: one map row per two steps, trees that are not
// grown yet (and not falling) grow one stage.
void Game::growTrees() {
    if (++growthCall_ < 2) return;
    growthCall_ = 0;
    // Fields: a row every 1 then 2 sweep calls in turn, each field one stage
    // closer to ripe (3).
    if (++fieldCount_ >= (fieldPhase_ ? 2 : 1)) {
        fieldCount_ = 0;
        fieldPhase_ = !fieldPhase_;
        int fy = fieldRow_;
        fieldRow_ = (fieldRow_ + 1) & 0xFF;
        if (fy < world_.height())
            for (int x = 0; x < world_.width(); ++x) {
                u16 obj = world_.object({x, fy});
                if ((obj & 0xFC00) == 0xD000 && (obj & 7) != 3) world_.setObject({x, fy}, static_cast<u16>(obj + 1));
                // Geologists' signs (class 0x18) count down and go.
                if ((obj & 0xFC00) == 0xD800) {
                    if (obj & 0x1F) world_.setObject({x, fy}, static_cast<u16>(obj - 1));
                    else world_.setObject({x, fy}, 0), updateBuildQualityNeighbourhood(world_, {x, fy});
                }
            }
    }
    int y = growthRow_;
    growthRow_ = (growthRow_ + 1) & 0xFF;
    if (y >= world_.height()) return;
    for (int x = 0; x < world_.width(); ++x) {
        NodePos p{x, y};
        u16 obj = world_.object(p);
        if ((obj & kTreeTypeMask) != kTreeType || (obj & kTreeFalling) || treeStage(obj) == 3) continue;
        world_.setObject(p, static_cast<u16>(obj + 0x10));
    }
}

// Finished buildings with a worker job ask for one (a person request, the
// game's: priority 50, served with the other requests).
void Game::requestWorkers() {
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        Building& b = buildings_[i];
        if (!b.used || !b.finished || b.workerRequested || b.workerHome || isStorehouse(b)) continue;
        const BuildingTypeInfo& info = buildingType(b.type);
        int job = info.workerJob();
        if (info.category() != 1 || job == 0xFF || job >= kJobTypes) continue;
        addPersonRequest(static_cast<u16>(i), job);
        b.workerRequested = true;
    }
}

// A worker for a building: from the nearest storehouse that has one, or a
// helper and the job's tool (who takes the job there).
bool Game::servePerson(const WareRequest& r) {
    if (r.job >= kFirstSoldierJob && r.job < kFirstSoldierJob + 5) return serveSoldier(r);
    if (r.job == kJobBuilder && !buildings_[r.building].finished) return serveBuilder(r);
    Building& b = buildings_[r.building];
    const int job = r.job;
    if (!b.used || !b.finished || b.workerHome) return true;  // nothing (more) to do
    const int tool = jobFigure(0, job).tool;
    u16 storeId = nearestStorehouse(b.player, b.flag, [&](const Building& st) {
        if (st.stock.people[static_cast<std::size_t>(job)] > 0) return true;
        bool hasTool = tool == 0xFF || (tool < kWareTypes && st.stock.wares[static_cast<std::size_t>(tool)] > 0);
        return hasTool && st.stock.people[kJobHelper] > 0;
    }, kRequestReach);
    if (storeId == kNone) {
        notePersonOverseas(b.player, b.flag, job);
        return false;
    }
    Building* store = &buildings_[storeId];
    Inventory& stock = store->stock;
    const Flag* from = network_.flag(store->flag);
    const Flag* to = network_.flag(b.flag);
    if (!from || !to) return false;
    auto path = figures_.pathBetweenFlags(from->pos, to->pos);
    if (!path) return false;
    if (stock.people[static_cast<std::size_t>(job)] <= 0) {
        // A helper takes the job's tool and becomes the worker.
        if (tool != 0xFF) --stock.wares[static_cast<std::size_t>(tool)];
        --stock.people[kJobHelper];
        ++stock.people[static_cast<std::size_t>(job)];
    }
    path->push_back(Dir::NorthWest);
    u16 id = figures_.spawn(b.player, static_cast<FigureJob>(job), FigureState::GoingToWork, from->pos, *path);
    figures_.at(id).building = r.building;
    --store->stock.people[static_cast<std::size_t>(job)];
    return true;
}

// The game's construction round (every 48 steps, builder on the site): after
// a material is built in, the counter runs 1..9; then the next one (boards
// first, then stones) is built in if it has arrived (else the counter is
// 0xFF and the site checks every round). When all are in, it is finished
// and the builder walks home.
void Game::constructionRound(Building& b) {
    if (b.counter >= 1 && b.counter <= 8) {
        ++b.counter;
        return;
    }
    const BuildingTypeInfo& info = buildingType(b.type);
    for (std::size_t k = 0; k < 2; ++k) {
        if (b.builtIn[k] >= info.material(static_cast<int>(k))) continue;
        if (b.delivered[k] > b.builtIn[k]) {
            ++b.builtIn[k];
            b.counter = 1;
        } else {
            b.counter = 0xFF;
        }
        return;
    }
    b.finished = true;
    if (buildingType(b.type).military()) b.recordOwner = static_cast<u8>(b.player), assignMilitaryRecords();
    b.builderPresent = false;
    b.animating = false;  // the builder's work is over
    if (b.type == 22) post(b, Notice::StorehouseReady);
    updateBuildQualityNeighbourhood(world_, {b.pos[0], b.pos[1]});
    if (b.builder < figures_.all().size()) {
        Figure& f = figures_.at(b.builder);
        // Home within the game's 250 by road, else he is lost.
        u16 storeId = homeFor(f.player, b.flag, kJobBuilder, 250);
        const Flag* siteFlag = network_.flag(b.flag);
        std::optional<std::vector<Dir>> p;
        if (storeId != kNone && siteFlag) p = figures_.pathBetweenFlags(siteFlag->pos, network_.flag(buildings_[storeId].flag)->pos);
        if (p) {
            std::vector<Dir> path{Dir::SouthEast};
            path.insert(path.end(), p->begin(), p->end());
            path.push_back(Dir::NorthWest);
            f.state = FigureState::GoingHome;
            f.building = storeId;
            figures_.go(f, path);
        } else {
            becomeLost(f);
        }
    }
    b.builder = kNone;
}

// A builder on his site, every step while the site shows no animation: he
// walks a pixel at a time to his spot (six per building, in front of it,
// from the nation's building records); there, with a material being built
// in, the site plays his work: the hammer from the left at spots 0 and 1,
// both hands at 2 and 3, the hammer from the right at 4 and 5. Then the next
// spot: from 0 to 1, from 5 to 4, else one either way at random.
void Game::builderStep(Figure& f, Building& site) {
    const std::size_t rec = static_cast<std::size_t>(((nations_[static_cast<std::size_t>(site.player % 8)] & 3) * 32 + site.type % 32) * 36);
    const u8 spot = std::min<u8>(site.builderSpot, 5);
    const int tx = static_cast<s8>(exeTableU8(ExeTable::BuildingSpots, rec + 18 + spot));
    const int ty = static_cast<s8>(exeTableU8(ExeTable::BuildingSpots, rec + 24 + spot));
    const int dx = tx - f.offX, dy = ty - f.offY;
    // The way to go, as the game picks it (0 east .. 5 north-east).
    u8 dir;
    if (dx < 1) dir = dy < 1 ? (dy < 0 ? 4 : 3) : 2;
    else dir = dy < 1 ? (dy < 0 ? 5 : 0) : 1;
    if (spot != f.spot) f.face = dir, f.spot = spot;
    static constexpr s8 kStepX[6] = {1, 1, -1, -1, -1, 1}, kStepY[6] = {0, 1, 1, 0, -1, -1};
    f.offX = static_cast<s8>(f.offX + kStepX[dir]), f.offY = static_cast<s8>(f.offY + kStepY[dir]);
    if (f.offX != tx || f.offY != ty) return;
    if (site.counter >= 1 && site.counter <= 9 && animations_) {
        site.animating = true;
        site.animIndex = static_cast<u16>((spot < 2 ? 3424 : spot < 4 ? 3386 : 3402) - 1);
    }
    if (spot == 0) site.builderSpot = 1;
    else if (spot == 5) site.builderSpot = 4;
    else site.builderSpot = static_cast<u8>(rng_.below(2) == 0 ? spot + 1 : spot - 1);
}

void Game::buildersStep() {
    for (std::size_t i = 0; i < figures_.all().size(); ++i) {
        const Figure& c = figures_.all()[i];
        if (!c.used || c.job != FigureJob::Builder || c.state != FigureState::Building || c.building >= buildings_.size()) continue;
        Building& site = buildings_[c.building];
        if (site.used && !site.finished && !site.animating) builderStep(figures_.at(static_cast<u16>(i)), site);
    }
}

// The game's input request (every 240 steps): each workshop asks for at most
// one ware, of the input with the least in store and on the way that is below
// its capacity; right away if that input has nothing at all, otherwise only
// when nothing is on the way to the building. A military building with
// only generals inside asks for no coins.
void Game::requestInputs() {
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        Building& b = buildings_[i];
        if (!b.used || !b.finished || isStorehouse(b)) continue;
        const BuildingTypeInfo& info = buildingType(b.type);
        if (info.category() == 2) continue;
        // (Whether its worker or soldiers are there does not matter to the game.)
        if (b.stopped) continue;  // production (or a military building's coins) stopped
        if (b.type >= 18 && b.type <= 21 && b.exhausted) continue;  // an exhausted mine
        if (info.military()) {
            // Nothing but generals inside: no coins asked for (an empty one asks).
            std::size_t lowest = 0;
            while (lowest < b.soldiers.size() && b.soldiers[lowest] == 0) ++lowest;
            if (lowest + 1 == b.soldiers.size()) continue;
        }
        int best = -1, bestCount = 0xFF, onTheWay = 0;
        for (std::size_t k = 0; k < 4; ++k) {
            if (info.input(static_cast<int>(k)) == 0xFF) break;
            onTheWay += b.inputsOrdered[k];
            int count = b.inputs[k] + b.inputsOrdered[k];
            if (count < info.inputCapacity(static_cast<int>(k)) && count < bestCount) best = static_cast<int>(k), bestCount = count;
        }
        if (best < 0) continue;
        bool urgent = bestCount == 0;  // nothing in store, nothing on the way
        if (!urgent && onTheWay != 0) continue;
        ++b.inputsOrdered[static_cast<std::size_t>(best)];
        addRequest(static_cast<u16>(i), info.input(best));
    }
}

// How much building `bi` wants a ware (the game's rule): a construction
// site waiting for it, its construction weight; a working building with the
// ware as an input that is not full, (3 x weight + 100 - filled %) / 4 (a
// military building: + 40 per zone, nothing when only generals are inside;
// nothing while its production is stopped);
// a storehouse, 5 (beer, swords and shields more where they are short of
// each other); otherwise 0.
int Game::wareWant(u16 bi, int ware) const {
    const Building& b = buildings_[bi];
    const PlayerSettings& st = settings(b.player);
    const auto w = static_cast<std::size_t>(ware);
    if (!b.finished) {
        for (const WareRequest& r : requests_)
            if (r.used && !r.person() && r.building == bi && r.ware == ware) return st.construction[w];
        return 0;
    }
    if (isStorehouse(b)) {
        // Not one set to take no more of it in, or to send it out.
        if (b.storeWares[w]) return 0;
        // A harbour gathering an expedition wants its boards and stones more.
        int want = (ware == kWareBoards || ware == kWareStones) && b.harbour < harbours_.size() && harbours_[b.harbour].expedition ? 60 : 5;
        // Beer, swords and shields are kept in balance: one short of the
        // other two's mean is wanted 5 more for each piece it lacks.
        constexpr int kBeer = 10, kSword = 28, kShield = 29;
        if (ware == kBeer || ware == kSword || ware == kShield) {
            const auto& sw = b.stock.wares;
            const int beer = sw[kBeer], sword = sw[kSword], shield = sw[kShield];
            const int lack = ware == kBeer ? (shield + sword) / 2 - beer : ware == kSword ? (shield + beer) / 2 - sword : (sword + beer) / 2 - shield;
            if (lack > 0) want = std::min(100, want + 5 * lack);
        }
        return want;
    }
    if (b.stopped) return 0;  // production stopped: it wants nothing
    const BuildingTypeInfo& info = buildingType(b.type);
    for (int k = 0; k < 4; ++k) {
        if (info.input(k) != ware) continue;
        const int cap = info.inputCapacity(k);
        if (cap == 0) return 0;
        const auto ks = static_cast<std::size_t>(k);
        const int filled = 100 * (b.inputs[ks] + b.inputsOrdered[ks]) / cap;
        if (filled >= 100) return 0;
        int want = (3 * st.weight[static_cast<std::size_t>(b.type)][w] + 100 - filled) / 4;
        if (info.military()) {
            // Closer to the border, coins are wanted more; with nothing but
            // generals inside, not at all.
            want = std::min(100, want + 40 * b.zone);
            bool lower = false;
            for (std::size_t r = 0; r + 1 < b.soldiers.size(); ++r) lower |= b.soldiers[r] > 0;
            if (!lower && b.soldiers.back() > 0) return 0;
        }
        return want;
    }
    return 0;
}

// The destination round (every 80 steps): every ware lying at a flag without
// a destination searches outwards over the roads (cost up to 245); of the
// first 10 buildings that want it, the one with the most want less a tenth
// of the cost (at least 1) gets it.
void Game::assignDestinations() {
    constexpr int kMaxCost = 245, kCandidates = 10;
    std::vector<u16> buildingAt(network_.flagCount(), kNone);
    for (std::size_t i = 0; i < buildings_.size(); ++i)
        if (buildings_[i].used && buildings_[i].flag < buildingAt.size()) buildingAt[buildings_[i].flag] = static_cast<u16>(i);
    for (std::size_t wi = 0; wi < wares_.size(); ++wi) {
        Ware& w = wares_[wi];
        if (!w.used || w.flag == kNone || w.destination != kNone || w.carrier != kNone) continue;
        u16 best = kNone;
        int bestScore = 0, candidates = 0;
        for (auto [fl, cost] : network_.flagsByCost(w.flag, kMaxCost)) {
            if (fl == w.flag) continue;
            u16 bi = buildingAt[fl];
            if (bi == kNone || buildings_[bi].player != w.player) continue;
            int want = wareWant(bi, w.type);
            if (want <= 0) continue;
            int score = want > cost / 10 ? want - cost / 10 : 1;
            if (score > bestScore) best = bi, bestScore = score;
            if (++candidates >= kCandidates) break;
        }
        if (best == kNone) continue;
        Building& b = buildings_[best];
        if (!b.finished) {
            // It takes the place of one of the site's requests.
            for (WareRequest& q : requests_)
                if (q.used && !q.person() && q.building == best && q.ware == w.type) {
                    q.used = false;
                    break;
                }
        } else if (!isStorehouse(b)) {
            const BuildingTypeInfo& info = buildingType(b.type);
            for (std::size_t k = 0; k < 4; ++k)
                if (info.input(static_cast<int>(k)) == w.type) {
                    ++b.inputsOrdered[k];
                    break;
                }
        }
        w.destination = best;
        auto r = network_.nextRoadToward(w.flag, b.flag);
        w.nextRoad = r ? *r : kNone;
    }
}

// A request starts with the player's weight of the building type for the
// ware (the construction weight for a site).
void Game::addRequest(u16 building, int ware) {
    const Building& b = buildings_[building];
    const PlayerSettings& st = settings(b.player);
    const auto w = static_cast<std::size_t>(ware);
    u8 priority = b.finished ? st.weight[static_cast<std::size_t>(b.type)][w] : st.construction[w];
    // A military building's: 40 per zone instead (the game's; 100 when that
    // and the weight would pass 100).
    if (b.finished && buildingType(b.type).military()) priority = static_cast<u8>(priority + 40 * b.zone <= 100 ? 40 * b.zone : 100);
    putRequest({building, static_cast<u8>(ware), priority});
}

void Game::putRequest(const WareRequest& r) {
    for (WareRequest& q : requests_)
        if (!q.used) {
            q = r;
            q.used = true;
            return;
        }
    requests_.push_back(r);
    requests_.back().used = true;
}

void Game::addPersonRequest(u16 building, int job, int priority, int slot) {
    WareRequest r{building, 0, static_cast<u8>(std::clamp(priority, 0, 100))};
    r.job = static_cast<u8>(job);
    if (slot >= 0 && (static_cast<std::size_t>(slot) >= requests_.size() || !requests_[static_cast<std::size_t>(slot)].used)) {
        if (static_cast<std::size_t>(slot) >= requests_.size()) {
            WareRequest none{kNone, 0, 0};
            none.used = false;
            requests_.resize(static_cast<std::size_t>(slot) + 1, none);
        }
        requests_[static_cast<std::size_t>(slot)] = r;
        requests_[static_cast<std::size_t>(slot)].used = true;
        return;
    }
    putRequest(r);
}

// The request round (every 16 steps, the game's rule): every waiting request
// gains 1 priority (at most 100); the 20 highest are tried, each by the
// cheapest storehouse to reach that has the ware. One that cannot be served
// loses 40 (at least 0).
void Game::serveRequests() {
    constexpr std::size_t kServed = 20;
    std::vector<std::size_t> top;
    for (std::size_t i = 0; i < requests_.size(); ++i) {
        WareRequest& r = requests_[i];
        if (!r.used) continue;
        r.priority = static_cast<u8>(std::min(100, r.priority + 1));
        if (top.size() < kServed) {
            top.push_back(i);
            continue;
        }
        // Replace the lowest of the 20 (the first of equals) if this one is higher.
        auto low = std::min_element(top.begin(), top.end(), [&](std::size_t a, std::size_t b) { return requests_[a].priority < requests_[b].priority; });
        if (r.priority > requests_[*low].priority) *low = i;
    }
    // Served in the order of the 20 places (one replaced takes its place).
    std::vector<bool> served(requests_.size(), false);
    for (std::size_t i : top) {
        WareRequest& r = requests_[i];
        // A request for a person (a road's carrier too) is tried at
        // priority 40, which drops to 0 when nobody can be sent.
        if (r.road != kNone) {
            if (serveRoad(r)) served[i] = true;
            else r.priority = 0;
            continue;
        }
        Building& b = buildings_[r.building];
        if (!b.used) {
            served[i] = true;
            continue;
        }
        if (r.person()) {
            if (servePerson(r)) served[i] = true;
            else r.priority = 0;
            continue;
        }
        // A harbour's own request for what another island waits for: done
        // when a harbour other than the one it was made for has the ware.
        const bool own = r.origin != kNone;
        if (own && b.harbour != r.origin && b.stock.wares[r.ware] > 0) {
            served[i] = true;
            continue;
        }
        u16 storeId = nearestStorehouse(b.player, b.flag, [&](const Building& st) { return st.stock.wares[r.ware] > 0 && (!own || &st != &b); }, kRequestReach);
        Building* store = storeId == kNone ? nullptr : &buildings_[storeId];
        if (store && (r.ware == kWareBoards || r.ware == kWareStones) && emergencyHolds(r.building, r.ware, store->stock.wares[r.ware])) store = nullptr;
        if (store && newWare(b.player, r.ware, store->flag, r.building)) {
            --store->stock.wares[r.ware];
            served[i] = true;
            continue;
        }
        r.priority = static_cast<u8>(r.priority > 40 ? r.priority - 40 : 0);
        if (harbours_.empty()) continue;
        if (own) {
            // It moves on to the next harbour (by record) that shares a sea.
            if (b.harbour < harbours_.size()) r.building = nextHarbour(b.harbour);
        } else if (r.harbour == kNone && b.type != 23) {
            // Nobody on the island has it: its harbour waits for it from overseas.
            const u16 h = harbourFrom(b.player, b.flag);
            r.harbour = h == kNone ? kNoHarbour : h;
        }
    }
    // Served requests free their slots (a request for a building that is
    // gone too).
    for (std::size_t i = 0; i < requests_.size(); ++i)
        if (requests_[i].used && (served[i] || (requests_[i].road == kNone && !buildings_[requests_[i].building].used))) requests_[i].used = false;
    while (!requests_.empty() && !requests_.back().used) requests_.pop_back();
}

bool Game::emergencyHolds(u16 bi, int ware, int stock) {
    const Building& b = buildings_[bi];
    Emergency& e = emergency_[static_cast<std::size_t>(b.player & 7)];
    bool haveCutter = false, haveSawmill = false;
    for (const Building& o : buildings_)
        if (o.used && o.finished && o.player == b.player) haveCutter |= o.type == 0, haveSawmill |= o.type == 5;
    if (haveCutter && haveSawmill) {
        if (e.on) {
            e.on = false;
            post(b.player, Notice::EmergencyOff, {b.pos[0], b.pos[1]});
        }
        return false;
    }
    if (!e.on) {
        // What building the missing ones would take of this ware.
        int need = 0;
        if (!haveSawmill) need += buildingType(5).material(ware == kWareStones ? 1 : 0);
        if (!haveCutter && ware == kWareBoards) need += buildingType(0).material(0);
        if (need == 0 || need < stock) return false;
        e = {true, kNone, kNone};
        post(b.player, Notice::EmergencyOn, {b.pos[0], b.pos[1]});
        return true;
    }
    u16& chosen = b.type == 0 ? e.woodcutter : e.sawmill;
    if (b.type != 0 && b.type != 5) return true;
    if (chosen == bi) return false;
    if (chosen == kNone && !(b.type == 0 ? haveCutter : haveSawmill)) {
        chosen = bi;
        return false;
    }
    return true;
}

// The first product in the output slots goes onto the flag; the destination
// round then finds where it goes.
// A product made: the worker carries it out to the flag (one step, drawn
// with the ware), sets it down and walks back in (the game's way). With the
// flag full he waits inside for the next round.
bool Game::putOutProduct(Building& b) {
    for (u8& slot : b.outputs) {
        if (slot == 0xFF) continue;
        const Flag* flag = network_.flag(b.flag);
        if (!flag || freeSlot(*flag) < 0) return true;  // the flag is full: try again next round
        const int job = buildingType(b.type).workerJob();
        const u16 id = figures_.spawn(b.player, static_cast<FigureJob>(job == 0xFF ? 0 : job), FigureState::CarryingOut, {b.pos[0], b.pos[1]}, {Dir::SouthEast});
        Figure& f = figures_.at(id);
        f.building = static_cast<u16>(&b - buildings_.data());
        f.task = slot;
        f.species = 0;  // 0 on the way out, 1 on the way back
        f.carryItem = static_cast<u8>(wareGraphic(slot));
        b.workerHome = false;
        slot = 0xFF;
        return true;
    }
    return false;  // nothing left
}

void Game::carrierOutReady(Figure& f) {
    Building* b = f.building < buildings_.size() && buildings_[f.building].used ? &buildings_[f.building] : nullptr;
    if (f.species == 0) {
        // At the flag: the ware goes down (or, if the flag filled up meanwhile, back in).
        if (b && !newWare(f.player, f.task, b->flag, kNone))
            for (u8& slot : b->outputs)
                if (slot == 0xFF) {
                    slot = f.task;
                    break;
                }
        if (!b) {
            f = Figure{};
            return;
        }
        f.carryItem = 0xFF, f.species = 1;
        figures_.go(f, {Dir::NorthWest});
        return;
    }
    if (b) b->workerHome = true;  // back inside
    f = Figure{};
}

// End of a work cycle (the game's rule): workers who work outside bring their
// product themselves; workshops put theirs into a free output slot.
void Game::endCycle(Building& b) {
    int product;
    switch (b.type) {
        case 0: case 1: case 2: case 3: case 4: case 6: return;
        case 13: {  // metalworks: a tool, picked at random with the player's tool weights
            const auto& tools = settings(b.player).tools;
            int sum = 0;
            for (u8 t : tools) sum += t;
            if (sum == 0) return;  // every tool set to nothing: no product
            int r = static_cast<int>(rng_.below(static_cast<std::uint32_t>(sum)));
            product = kFirstTool;
            for (int t = 0; t < kToolTypes; ++t) {
                r -= tools[static_cast<std::size_t>(t)];
                if (r < 0) {
                    product = kFirstTool + t;
                    break;
                }
            }
            break;
        }
        case 14:  // armory: shield and sword in turn
            product = b.alternate ? 28 : 29;
            b.alternate = !b.alternate;
            break;
        case 16:  // shipyard: boats (in ship mode the work is at the hull)
            if (b.shipMode) return;
            product = 30;
            break;
        case 8:  // donkey breeder: a donkey (job 29) for a busy road, else for the storehouse
            if (u16 st = nearestStorehouse(b.player, b.flag); st != kNone) ++buildings_[st].stock.people[29];
            return;
        default: product = buildingType(b.type).product(); break;
    }
    if (product == 0xFF) return;
    const int slots = std::min(4, buildingType(b.type).outputSlots());
    for (int i = 0; i < slots; ++i)
        if (b.outputs[static_cast<std::size_t>(i)] == 0xFF) {
            b.outputs[static_cast<std::size_t>(i)] = static_cast<u8>(product);
            countProduced(b.player, product);
            return;
        }
}

// Every 48 steps, like the game: put a product out, count the wait between
// cycles, or look for work.
void Game::productionRound() {
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        Building& b = buildings_[i];
        if (b.used && !b.finished && b.builderPresent) {
            constructionRound(b);
            continue;
        }
        if (b.used && b.finished && b.occupied && buildingType(b.type).military() && b.promotionCounter < 100)
            b.promotionCounter += buildingType(b.type).size();
        if (isStorehouse(b)) {
            // The headquarters' reserve takes a soldier of each rank it lacks from the stock.
            if (b.used && b.finished && b.type == kBuildingHeadquarters)
                for (std::size_t r = 0; r < 5; ++r) {
                    int& n = b.stock.people[kFirstSoldierJob + r];
                    if (b.reserveHeld[r] < b.reserveWanted[r] && n > 0) --n, ++b.reserveHeld[r];
                }
            takeOut(static_cast<u16>(i));
        }
        if (!b.used || !b.finished || buildingType(b.type).category() != 1) continue;
        // Every 960 steps the work counted makes the new productivity.
        if ((cycle() + 2) % 960 == 0) {
            int p = (3 * b.workCount + 2 * b.productivity) / 3;
            b.productivity = p >= 97 ? 100 : p;
            b.workCount = 0;
        }
        bool hasOutput = std::any_of(b.outputs.begin(), b.outputs.end(), [](u8 v) { return v != 0xFF; });
        if (hasOutput && b.workerHome) {
            putOutProduct(b);
            ++b.workCount;
        } else if (b.waiting) {
            b.workCount += 2;
            if (++b.waitCount >= buildingType(b.type).cycleWait()) {
                if (b.workerHome) {
                    b.waiting = false, b.waitCount = 0;
                    endCycle(b);
                } else {
                    --b.waitCount;
                }
            }
        } else if (b.workerHome && !b.stopped) {
            if (startWork(static_cast<u16>(i))) b.workCount += 2;
        }
    }
}

namespace {

enum class Work : u8 { None, Fell, Plant, Quarry, Fish, Harvest, Sow, Hunt, Ship };

constexpr u16 kFieldTypeMask = 0xFC00, kFieldType = 0xD000;
// A ship being built: low nibble a (0..2), bits 4..7 b (0..3).
constexpr u16 kHullType = 0xE400;

bool isGrownTree(u16 o) { return (o & kTreeTypeMask) == kTreeType && treeStage(o) == 3 && !(o & kTreeFalling); }
bool isGranite(u16 o) { return (o & 0xFC00) == 0xCC00; }
bool isRipeField(u16 o) { return (o & kFieldTypeMask) == kFieldType && (o & 7) == 3; }

// The forester's and the sower's test: quality bit 0x08 clear (plain land,
// nothing in the way; a small decoration may be there, and the node need
// not be the player's).
bool plantable(const World& w, NodePos p, int) { return (w.quality(p) & 0x08) == 0; }

// The fisher's test: water all around and fish in the resource layer.
bool fishable(const World& w, NodePos p) {
    u8 r = w.resources(p);
    return (terrainMaskAround(w, p) & terrain_mask::kAllWater) && (r & 0x18) == 0 && (r & 7) != 0;
}

bool workValid(const World& w, Work work, NodePos p, int player) {
    switch (work) {
        case Work::Fell: return isGrownTree(w.object(p));
        case Work::Plant: case Work::Sow: return plantable(w, p, player);
        case Work::Quarry: return isGranite(w.object(p));
        case Work::Fish: return fishable(w, p);
        case Work::Harvest: return isRipeField(w.object(p));
        case Work::Ship: return w.object(p) == 0 || (w.object(p) & 0xFC00) == kHullType;
        default: return false;
    }
}

// Where the work animation of `work` starts (record index), or -1.
// The fisher's depends on the direction it faces the water.
int workAnimation(Work work, int dir) {
    static constexpr int kFish[6] = {2701, 2762, 2823, 2518, 2579, 2640};
    switch (work) {
        case Work::Fell: return 89;
        case Work::Quarry: return 178;
        case Work::Plant: return 211;
        case Work::Sow: return 743;
        case Work::Harvest: return 895;
        case Work::Fish: return kFish[dir % 6];
        case Work::Hunt: return 2906;  // butchering
        default: return -1;
    }
}

// Where a building's work animation starts, per nation and type (0xFFFF: none),
// in the imported table.

// The stump a felled tree leaves (it goes away in the world sweep).
constexpr u16 kStump = 0xD79F;

// Ware a worker brings home after the work, if any.
int workProduct(Work work) {
    switch (work) {
        case Work::Fell: return 0;     // wood
        case Work::Quarry: return 2;   // stones
        case Work::Fish: return 6;     // fish
        case Work::Harvest: return 4;  // grain
        case Work::Hunt: return 7;     // meat
        default: return 0xFF;
    }
}

}  // namespace

void Game::startBuildingAnimation(Building& b) {
    if (!animations_) return;
    u16 start = exeTableU16(ExeTable::BuildingAnims, static_cast<std::size_t>((nations_[static_cast<std::size_t>(b.player % 8)] & 3) * 32 + b.type % 32));
    if (start == 0xFFFF) return;
    b.animating = true;
    b.animIndex = static_cast<u16>(start - 1);
}

// Every 2 steps, like the game: building animations move on (with their sounds).
void Game::advanceBuildingAnimations() {
    if (!animations_) return;
    for (Building& b : buildings_) {
        if (!b.used || !b.animating) continue;
        AnimStep st = advanceAnimation(*animations_, b.animIndex, b.animBack);
        if (st.sound) soundEvents_.push_back({st.sound, {b.pos[0], b.pos[1]}});
        if (st.ended) b.animating = false;
    }
}

// The direction a catapult turns to, the game's rule on the plain node
// numbers (columns doubled, odd rows half a column on; rows doubled): within
// the wedge of each of the six directions.
int Game::catapultTurn(NodePos home, NodePos at) {
    const int dx = (2 * at.x + (at.y & 1)) - (2 * home.x + (home.y & 1)), dy = 2 * (at.y - home.y);
    if (dx >= 0) return dx >= dy ? (-dx <= dy ? 0 : 5) : 1;
    return -dx >= dy ? (dx <= dy ? 3 : 4) : 2;
}

bool Game::startWork(u16 buildingId) {
    Building& b = buildings_[buildingId];
    const NodePos home{b.pos[0], b.pos[1]};
    // Search kind parameters (radius, candidates) and the worker's job, as
    // the game's work-start rules use them.
    struct Search {
        Work work;
        int radius, maxCount, job;
    };
    std::vector<Search> searches;
    bool exhaustible = false;
    switch (b.type) {
        case 0: searches = {{Work::Fell, 6, 5, 1}}; break;
        case 1: searches = {{Work::Plant, 6, 8, 3}}; break;
        case 2: searches = {{Work::Quarry, 8, 2, 5}}; exhaustible = true; break;
        case 3: searches = {{Work::Fish, 8, 3, 2}}; exhaustible = true; break;
        case 6: searches = {{Work::Harvest, 2, 3, 7}, {Work::Sow, 2, 4, 30}}; break;
        case 4: searches = {{Work::Hunt, 21, 1, 6}}; break;
        case 31:  // catapult
            return catapultWork(buildingId);
        case 18: case 19: case 20: case 21:  // gold, iron, coal and granite mines
        case 30: {                           // well
            if (b.exhausted) return false;
            const bool well = b.type == 30;
            if (!well && b.inputs[0] + b.inputs[1] + b.inputs[2] + b.inputs[3] < 1) return false;  // no food
            // Resource kind and mountain resource the search wants.
            static constexpr u8 kMineResource[4] = {0x10, 0x08, 0x00, 0x18};
            const u8 kind = well ? 0x20 : 0x40;
            const u8 sub = well ? 0x00 : kMineResource[b.type - 18];
            auto found = spiralSearch(world_, home, 2, 1, [&](NodePos p) {
                u8 r = world_.resources(p);
                return (r & 0xE0) == kind && (r & 0x18) == sub && (r & 7) != 0;
            }, true);
            if (found.empty()) {
                b.exhausted = true;  // reported once; the building stops for good
                post(b, well ? Notice::WellDry : Notice::MineExhausted);
                return false;
            }
            if (!well) {
                // One unit of the resource and one food are used up.
                world_.setResources(found[0], static_cast<u8>(world_.resources(found[0]) - 1));
                for (int& food : b.inputs)
                    if (food > 0) {
                        --food;
                        break;
                    }
            }
            b.waiting = true;
            b.waitCount = 0;
            startBuildingAnimation(b);
            return true;
        }
        case 16:  // shipyard: ships in ship mode, else boats like a workshop
            if (b.shipMode) {
                if (shipyardWork(buildingId)) return true;
                if (b.shipMode) return false;
            }
            [[fallthrough]];
        default: {
            // Workshops (and the well): every input must be in store; one of
            // each is used up and the cycle starts. The worker stays inside.
            const BuildingTypeInfo& info = buildingType(b.type);
            for (std::size_t k = 0; k < 4; ++k)
                if (info.input(static_cast<int>(k)) != 0xFF && b.inputs[k] <= 0) return false;
            for (std::size_t k = 0; k < 4; ++k)
                if (info.input(static_cast<int>(k)) != 0xFF) --b.inputs[k];
            b.waiting = true;
            b.waitCount = 0;
            startBuildingAnimation(b);
            return true;
        }
    }
    if (b.exhausted) return false;
    const Flag* flag = network_.flag(b.flag);
    if (!flag) return false;
    bool anyFound = false;
    for (const Search& sr : searches) {
        // Hunters look for a living, huntable animal nobody is after yet.
        std::unordered_map<int, u16> animalAt;
        if (sr.work == Work::Hunt)
            for (std::size_t i = 0; i < figures_.all().size(); ++i) {
                const Figure& a = figures_.all()[i];
                if (!a.used || a.job != FigureJob::Animal || (a.task & kAnimalDead) || a.hunter != kNone) continue;
                if (!animalSpecies(a.species).huntable) continue;
                animalAt.emplace(a.pos.y * world_.width() + a.pos.x, static_cast<u16>(i));
            }
        // Only places in the building's land region (the game's search, but
        // for the fisher's water).
        const u8 region = sr.work == Work::Fish ? 0xFF : landAt(home);
        std::vector<NodePos> places = spiralSearch(world_, home, sr.radius, sr.maxCount, [&](NodePos p) {
            if (region != 0xFF && landAt(p) != region) return false;
            if (sr.work == Work::Hunt) return animalAt.count(p.y * world_.width() + p.x) > 0;
            if (sr.work == Work::Fell && !fellable(treeSpecies(world_.object(p)))) return false;
            return workValid(world_, sr.work, p, b.player);
        });
        if (places.empty()) continue;
        anyFound = true;
        NodePos target = places[rng_.below(static_cast<std::uint32_t>(places.size()))];
        auto path = offRoadPath(flag->pos, target, 60);
        if (!path) continue;
        // Fishers stand on the shore next to the water node.
        if (sr.work == Work::Fish && !path->empty()) path->pop_back();
        std::vector<Dir> steps{Dir::SouthEast};  // out of the building to its flag
        steps.insert(steps.end(), path->begin(), path->end());
        u16 id = figures_.spawn(b.player, static_cast<FigureJob>(sr.job), FigureState::GoingOut, home, steps);
        Figure& f = figures_.at(id);
        f.building = buildingId;
        f.workPos = target;
        f.task = static_cast<u8>(sr.work);
        if (sr.work == Work::Hunt) f.target = 6, f.spot = 0;  // his tries; looking for it
        b.workerHome = false;
        b.waiting = true;
        b.waitCount = 0;
        return true;
    }
    // Quarry and fisher: nothing left in reach; they stop looking for good
    // (not when the place found cannot be walked to this time).
    if (exhaustible && !anyFound) {
        b.exhausted = true;
        post(b, b.type == 3 ? Notice::NoFish : Notice::NoStones);
    }
    return false;
}

void Game::workerReady(u16 id, Figure& f) {
    (void)id;
    if (f.building >= buildings_.size() || !buildings_[f.building].used) {
        // Its building is gone: home from a flag, else lost, as in the game.
        if (auto fl = network_.flagAt(f.pos); fl && network_.flag(*fl)->player == f.player) sendHome(f, *fl);
        else becomeLost(f);
        return;
    }
    Building& b = buildings_[f.building];
    const auto work = static_cast<Work>(f.task);
    if (work == Work::Hunt && (f.state == FigureState::GoingOut || f.state == FigureState::Working)) {
        hunterReady(id, f, b);
        return;
    }
    switch (f.state) {
        case FigureState::GoingToWork:
            if (buildingType(b.type).military()) soldierArrived(b, static_cast<int>(f.job));
            else if (isStorehouse(b)) ++b.stock.people[static_cast<std::size_t>(f.job)];  // sent to a harbour
            else {
                if (b.type == 29 && !b.workerHome) post(b, Notice::LookoutOccupied);  // the scout is in
                b.workerHome = true;
            }
            f = Figure{};
            return;
        case FigureState::GoingOut: {
            // Something else may have happened to the spot meanwhile.
            bool ok = workValid(world_, work, f.workPos, f.player);
            f.state = FigureState::Working;
            int start = ok && animations_ ? workAnimation(work, f.walkDir ? static_cast<int>(*f.walkDir) : 0) : -1;
            if (start > 0) {
                f.animating = true;
                f.animIndex = static_cast<u16>(start - 1);
                f.workTimer = 0;
                return;
            }
            f.workTimer = !ok                ? 0
                          : work == Work::Fell ? kFellSteps + 4 * kFallStageSteps
                                               : kPlantSteps;
            if (!ok) f.task = static_cast<u8>(Work::None);
            return;
        }
        case FigureState::Working: {
            if (f.animating) {
                AnimStep st = advanceAnimation(*animations_, f.animIndex, f.animBack);
                if (st.sound) soundEvents_.push_back({st.sound, f.pos});
                if (st.object >= 0) {
                    // Changes to the tree being felled: falling stages, then the stump.
                    u16 o = world_.object(f.workPos);
                    if ((o & 0xFC00) == 0xC400) {
                        if (st.object == 4) world_.setObject(f.workPos, kStump), updateBuildQualityNeighbourhood(world_, f.workPos);
                        else world_.setObject(f.workPos, static_cast<u16>((o & 0xFFCF) | st.object << 4 | 0x08));
                    }
                }
                if (!st.ended) return;
                f.animating = false;
            } else if (f.workTimer > 0) {
                --f.workTimer;
                if (work == Work::Fell && f.workTimer < 4 * kFallStageSteps) {
                    // The tree falls: stages 0..3 of its falling sprites.
                    u16 o = world_.object(f.workPos);
                    int stage = 3 - f.workTimer / kFallStageSteps;
                    world_.setObject(f.workPos, static_cast<u16>((o & 0xFFC0) | kTreeFalling | stage << 4));
                }
                return;
            }
            switch (work) {
                case Work::Fell:
                    if ((world_.object(f.workPos) & 0xFC00) == 0xC400) world_.setObject(f.workPos, kStump);
                    break;
                case Work::Harvest: {
                    // What is left of the field (the game's object 0xD680 | 5 x variant + 36),
                    // which goes in a few sweeps like a stump.
                    const u16 o = world_.object(f.workPos);
                    world_.setObject(f.workPos, static_cast<u16>(0xD680 | (5 * ((o & 0x300) >> 8) + 36)));
                    break;
                }
                case Work::Plant: {
                    int species = kPlantedSpecies[rng_.below(std::size(kPlantedSpecies))];
                    world_.setObject(f.workPos, treeObject(species, 0));
                    break;
                }
                case Work::Sow:  // a fresh field, of one of the two looks at random
                    world_.setObject(f.workPos, static_cast<u16>(kFieldType | rng_.below(2) << 8));
                    break;
                case Work::Quarry: {
                    // One stone less; the rock is gone after its last one.
                    u16 o = world_.object(f.workPos);
                    world_.setObject(f.workPos, (o & 7) > 1 ? static_cast<u16>(o - 1) : u16{0});
                    break;
                }
                case Work::Fish: world_.setResources(f.workPos, static_cast<u8>(world_.resources(f.workPos) - 1)); break;
                case Work::Ship: shipwrightWorked(f); break;
                default: break;
            }
            if (work != Work::None && work != Work::Hunt && work != Work::Ship) updateBuildQualityNeighbourhood(world_, f.workPos);
            int product = workProduct(work);
            if (product != 0xFF) f.carryItem = static_cast<u8>(wareGraphic(product));
            // Back home: off-road to the flag, then into the building.
            const Flag* flag = network_.flag(b.flag);
            auto path = flag ? offRoadPath(f.pos, flag->pos, 60) : std::nullopt;
            std::vector<Dir> steps = path ? *path : std::vector<Dir>{};
            steps.push_back(Dir::NorthWest);
            f.state = FigureState::Returning;
            figures_.go(f, steps);
            return;
        }
        case FigureState::Returning: {
            // He puts his product down at the flag as he comes past it (the
            // game's: a full flag and it is lost), and goes in.
            int product = workProduct(work);
            if (product != 0xFF && newWare(b.player, product, b.flag, kNone)) countProduced(b.player, product);
            b.workerHome = true;
            f = Figure{};
            return;
        }
        default: return;
    }
}

// The game's hunter. He walks to where his search (kind 9) found an animal
// and looks within 2 of him (kind 8) for one nobody hunts; without, he
// searches again from there (kind 9) while he has tries left (6), else he goes
// home. Found, he waits for it: on its next step he shoots it, facing it
// (the shot animations by direction) and it stops. Then it lies dead, he walks
// to it and butchers it (record 2906); then it is gone and he takes the meat
// home.
namespace {
enum HuntPhase : u8 { kHuntLooking = 0, kHuntWaiting = 1, kHuntShooting = 2, kHuntGoingToIt = 3, kHuntButchering = 4 };
constexpr int kHuntShot[6] = {2453, 2884, 2895, 2937, 2948, 2959};
}  // namespace

void Game::hunterGoHome(Figure& f, Building& b, bool withMeat) {
    if (withMeat) f.carryItem = static_cast<u8>(wareGraphic(workProduct(Work::Hunt)));
    else f.task = static_cast<u8>(Work::None);
    f.hunter = kNone;
    const Flag* flag = network_.flag(b.flag);
    auto path = flag ? offRoadPath(f.pos, flag->pos, 60) : std::nullopt;
    std::vector<Dir> steps = path ? *path : std::vector<Dir>{};
    steps.push_back(Dir::NorthWest);
    f.state = FigureState::Returning;
    figures_.go(f, steps);
}

void Game::hunterShoots(u16 hunter, const Figure& animal) {
    if (hunter >= figures_.all().size()) return;
    Figure& h = figures_.at(hunter);
    if (!h.used || h.state != FigureState::Working || h.spot != kHuntWaiting) return;
    h.spot = kHuntShooting;
    // Facing the animal, by the game's rule: in half nodes across (rows are
    // offset by half a node) and twice the rows down, the sloping directions
    // where the rows count more.
    const int dx = (2 * animal.pos.x + (animal.pos.y & 1)) - (2 * h.pos.x + (h.pos.y & 1));
    const int dy = 2 * animal.pos.y - 2 * h.pos.y;
    int dir;
    if (dx >= 0) dir = dy > dx ? 1 : dy < -dx ? 5 : 0;   // SE, NE, E
    else dir = dy > -dx ? 2 : dy < dx ? 4 : 3;           // SW, NW, W
    h.walkDir = static_cast<Dir>(dir);
    if (animations_) {
        h.animating = true;
        h.animIndex = static_cast<u16>(kHuntShot[dir] - 1);
        h.workTimer = 0;
    } else {
        h.workTimer = kShotSteps;
    }
}

void Game::hunterReady(u16 id, Figure& f, Building& b) {
    auto animalOk = [&](u16 a) {
        return a < figures_.all().size() && figures_.all()[a].used && figures_.all()[a].job == FigureJob::Animal &&
               figures_.all()[a].hunter == id;
    };
    // Searches: an unhunted, living, huntable animal on a node.
    auto huntableAt = [&](NodePos p) -> u16 {
        for (std::size_t i = 0; i < figures_.all().size(); ++i) {
            const Figure& a = figures_.all()[i];
            if (a.used && a.job == FigureJob::Animal && a.pos == p && !(a.task & kAnimalDead) && a.hunter == kNone &&
                animalSpecies(a.species).huntable)
                return static_cast<u16>(i);
        }
        return kNone;
    };
    if (f.state == FigureState::GoingOut) {
        if (f.spot == kHuntGoingToIt) {
            // At the dead animal: he butchers it.
            if (!animalOk(f.hunter)) return hunterGoHome(f, b, false);
            f.state = FigureState::Working;
            f.spot = kHuntButchering;
            if (animations_) {
                f.animating = true;
                f.animIndex = static_cast<u16>(workAnimation(Work::Hunt, 0) - 1);
                f.workTimer = 0;
            } else {
                f.workTimer = kButcherSteps;
            }
            return;
        }
        // Where the animal was: one within 2 of him?
        const u8 region = landAt(f.pos);
        auto inRegion = [&](NodePos p) { return region == 0xFF || landAt(p) == region; };
        auto near = spiralSearch(world_, f.pos, 2, 1, [&](NodePos p) { return inRegion(p) && huntableAt(p) != kNone; });
        if (!near.empty()) {
            const u16 a = huntableAt(near[0]);
            f.hunter = a;
            figures_.at(a).hunter = id;
            f.state = FigureState::Working;
            f.spot = kHuntWaiting;
            return;
        }
        if (f.target > 0) {
            --f.target;
            auto again = spiralSearch(world_, f.pos, 21, 1, [&](NodePos p) { return inRegion(p) && huntableAt(p) != kNone; });
            if (!again.empty())
                if (auto path = offRoadPath(f.pos, again[0], 60)) {
                    f.workPos = again[0];
                    figures_.go(f, *path);
                    return;
                }
        }
        return hunterGoHome(f, b, false);
    }
    // Working: waiting, shooting or butchering.
    if (!animalOk(f.hunter)) return hunterGoHome(f, b, false);
    if (f.spot == kHuntWaiting) return;  // the animal's next step decides
    if (f.animating) {
        AnimStep st = advanceAnimation(*animations_, f.animIndex, f.animBack);
        if (st.sound) soundEvents_.push_back({st.sound, f.pos});
        if (!st.ended) return;
        f.animating = false;
    } else if (f.workTimer > 0 && --f.workTimer > 0) {
        return;
    }
    Figure& a = figures_.at(f.hunter);
    if (f.spot == kHuntShooting) {
        // The animal falls; he goes over to it.
        a.task |= kAnimalDead;
        auto path = offRoadPath(f.pos, a.pos, 60);
        if (!path) {
            a = Figure{};
            return hunterGoHome(f, b, false);
        }
        f.spot = kHuntGoingToIt;
        f.workPos = a.pos;
        f.state = FigureState::GoingOut;
        figures_.go(f, *path);
        return;
    }
    // Butchered: the animal is gone, the meat goes home.
    a = Figure{};
    hunterGoHome(f, b, true);
}

// A shipyard in ship mode: it picks a shore node within 8 (5 candidates,
// at random) and the shipwright takes a board there each cycle. Without a
// shore in reach it goes back to boats.
bool Game::shipyardWork(u16 buildingId) {
    Building& b = buildings_[buildingId];
    const NodePos home{b.pos[0], b.pos[1]};
    auto siteOk = [&](NodePos p) {
        const u16 o = world_.object(p);
        if ((o & 0xFC00) == kHullType) return true;
        if (o != 0 || world_.roads(p) != 0 || !nodePassable(world_, p) || network_.flagAt(p)) return false;
        if (terrainMaskAround(world_, p) & terrain_mask::kAllWater) return false;
        for (int d = 0; d < kDirections; ++d)
            if (seaAt(world_.neighbour(p, static_cast<Dir>(d))) != 0xFF) return true;
        return false;
    };
    if (b.shipSite[0] >= 0 && !siteOk({b.shipSite[0], b.shipSite[1]})) b.shipSite[0] = b.shipSite[1] = -1;
    if (b.shipSite[0] < 0) {
        auto found = spiralSearch(world_, home, 8, 5, siteOk);
        if (found.empty()) {
            b.shipMode = false;
            post(b, Notice::NoShipSite);
            return false;
        }
        const NodePos p = found[rng_.below(static_cast<std::uint32_t>(found.size()))];
        b.shipSite[0] = p.x, b.shipSite[1] = p.y;
    }
    if (b.inputs[0] < 1) return false;
    const Flag* flag = network_.flag(b.flag);
    const NodePos site{b.shipSite[0], b.shipSite[1]};
    auto path = flag ? offRoadPath(flag->pos, site, 60) : std::nullopt;
    if (!path) {
        b.shipSite[0] = b.shipSite[1] = -1;
        return false;
    }
    std::vector<Dir> steps{Dir::SouthEast};
    steps.insert(steps.end(), path->begin(), path->end());
    u16 id = figures_.spawn(b.player, static_cast<FigureJob>(buildingType(b.type).workerJob()), FigureState::GoingOut, home, steps);
    Figure& f = figures_.at(id);
    f.building = buildingId;
    f.workPos = site;
    f.task = static_cast<u8>(Work::Ship);
    --b.inputs[0];
    b.workerHome = false;
    b.waiting = true;
    b.waitCount = 0;
    return true;
}

// One trip of the shipwright: the hull is laid down, then built up
// (3 stages of 4 trips); after the last the ship is there.
void Game::shipwrightWorked(Figure& f) {
    const NodePos p = f.workPos;
    const u16 o = world_.object(p);
    if ((o & 0xFC00) != kHullType) {
        world_.setObject(p, kHullType);
        updateBuildQualityNeighbourhood(world_, p);
        return;
    }
    int a = o & 0x0F, stage = (o >> 4) & 0x0F;
    if (++stage == 4) stage = 0, ++a;
    if (a < 3) {
        world_.setObject(p, static_cast<u16>(kHullType | stage << 4 | a));
        return;
    }
    world_.setObject(p, 0);
    updateBuildQualityNeighbourhood(world_, p);
    const std::size_t ship = createShip(f.player, p);
    if (f.building < buildings_.size()) buildings_[f.building].shipSite[0] = buildings_[f.building].shipSite[1] = -1;
    post(f.player, Notice::ShipBuilt, p, -1, static_cast<int>(ship));
}

// The catapult (the game's rule): with a stone in store it looks at the
// first 5 finished, occupied military buildings within 12 (ring search) and
// picks one at random; an enemy's is shot at (one of the player's own: no
// shot this cycle). A roll of 0..99 above 70 misses: the stone lands one
// node off (direction 0..4). The catapult turns that way (its animation per
// direction) and uses the stone.
bool Game::catapultWork(u16 id) {
    Building& b = buildings_[id];
    if (b.inputs[0] < 1) return false;
    const NodePos home{b.pos[0], b.pos[1]};
    auto found = spiralSearch(world_, home, 12, 5, [&](NodePos p) {
        const u16 o = world_.object(p);
        if ((o & 0xC000) != kObjectBuilding || (o & 0x3FFF) >= buildings_.size()) return false;
        const Building& t = buildings_[o & 0x3FFF];
        return t.used && t.finished && t.occupied && buildingType(t.type).military();
    });
    if (found.empty()) return false;
    const NodePos target = found[rng_.below(static_cast<std::uint32_t>(found.size()))];
    const Building& t = buildings_[world_.object(target) & 0x3FFF];
    if (friends(t.player, b.player)) return false;
    NodePos at = target;
    if (rng_.below(100) > 70) at = world_.neighbour(at, static_cast<Dir>(rng_.below(5)));
    --b.inputs[0];
    b.waiting = true;
    b.waitCount = 0;
    const int dir = catapultTurn(home, at);
    if (animations_) {
        b.animating = true;
        b.animIndex = static_cast<u16>(3206 + 30 * dir - 1);
    }
    // The game's stone: 22 steps of the swing, then 48 in the air (every step).
    shots_.push_back({b.player, home, at, tick_ + kShotSwing + kShotFlight});
    std::stable_sort(shots_.begin(), shots_.end(), [](const Shot& x, const Shot& y) { return x.lands < y.lands; });
    return true;
}

// Where it lands: an enemy's finished, occupied military building there loses
// its weakest soldier (its owner gets the game's letter); with none left inside
// the building is destroyed.
void Game::shotLands(const Shot& s) {
    const u16 o = world_.object(s.target);
    if (o == 0) {
        // On empty ground it stays there as a stone (decoration 3).
        world_.setObject(s.target, 0xC803);
        updateBuildQualityNeighbourhood(world_, s.target);
        return;
    }
    if ((o & 0xC000) != kObjectBuilding || (o & 0x3FFF) >= buildings_.size()) return;
    const u16 id = o & 0x3FFF;
    Building& t = buildings_[id];
    if (!t.used || !t.finished || !t.occupied || !buildingType(t.type).military() || friends(t.player, s.player)) return;
    post(t, Notice::Bombarded);
    for (int& n : t.soldiers)
        if (n > 0) {
            --n;
            ++stats_[static_cast<std::size_t>(s.player & 7)].kills;
            break;
        }
    int inside = 0;
    for (int n : t.soldiers) inside += n;
    if (inside == 0) {
        destroyBuilding(id);
        updateTerritory();
        resolveLandLoss();
    }
}

}  // namespace s2
