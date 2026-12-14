// SPDX-License-Identifier: GPL-3.0-or-later
// The game's own computer player. See docs/classic_ai.md for the rules.
#include "sim/classic_ai.h"

#include "core/exe_tables.h"
#include "sim/build_quality.h"
#include "sim/figures.h"
#include "sim/game.h"
#include "sim/roads.h"

#include <algorithm>

namespace s2 {

namespace {

constexpr u16 kNo = 0xFFFF;
constexpr int kMaxJobs = 300;

// Job types, and the part of the computer player that runs each (a job's
// result goes back to the part that asked for it).
enum JobType : u8 { kWait = 0, kSite = 1, kConnect = 2, kShortcut = 3, kPlace = 4, kExpand = 5, kTarget = 6, kBuild = 7, kMacro = 8 };
enum Runner : int { kRunWait, kRunSite, kRunConnect, kRunShortcut, kRunPlace, kRunExpand, kRunTarget, kRunBuild, kRunMacro };
constexpr std::array<int, 9> kHandler = {kRunWait, kRunSite, kRunConnect, kRunShortcut, kRunPlace, kRunExpand, kRunTarget, kRunBuild, kRunMacro};

// Field names per job type (indices into ClassicJob::f).
// kSite:    bld, x, y, found, size, cx, cy, ring, side, step, skip
// kConnect: x, y, mode, bld
// kShortcut: flagA, flagB, len
// kPlace:   bld, x, y, param, bits, count, result
// kExpand:  tx, ty, state, nx, ny, building
// kTarget:  x, y, mode, -, radius
// kBuild:   bld, x, y, param, status, retries
// kMacro:   macro, ox, oy, -, param, started, step, countdown, cx, cy, sx, sy
enum { kBld = 0, kX = 1, kY = 2 };
// Directions (as Dir): the building of a flag is north-west of it.
constexpr int kSouthEast = 1, kWest = 3, kNorthWest = 4, kNorthEast = 5;

constexpr std::array<int, 32> kKeepClear = [] {
    std::array<int, 32> a{};
    a[6] = 3;  // farm
    return a;
}();
constexpr std::array<int, 32> kSameTypeSpacing = [] {
    std::array<int, 32> a{};
    a[0] = 4, a[2] = 4, a[3] = 6, a[6] = 6, a[18] = a[19] = a[20] = a[21] = 3;
    return a;
}();
// The mountain resource each mine needs (resource bits 3-4).
int mineResource(int bld) { return bld == 18 ? 0x10 : bld == 19 ? 0x08 : bld == 20 ? 0x00 : 0x18; }

s32 pack(NodePos p) { return p.y << 16 | (p.x & 0xFFFF); }
NodePos unpack(s32 v) { return {v & 0xFFFF, (v >> 16) & 0xFFFF}; }

}  // namespace

// Everything the computer player needs from the game.
struct ClassicAccess {
    Game& g;
    ClassicAi& ai;
    World& w;
    RoadNetwork& net;
    const ClassicMap& map;
    std::vector<u8> marks;  // the search scratch layer

    ClassicAccess(Game& game, ClassicAi& a) : g(game), ai(a), w(game.world_), net(game.network_), map(game.classicMap_) {}

    int me() const { return ai.player; }
    int P(int offset) const { return exeTableU16(ExeTable::ClassicProfiles, static_cast<std::size_t>((ai.profile & 3) * 179 + offset / 2)); }
    int rnd(int n) { return static_cast<int>(g.rng_.below(static_cast<std::uint32_t>(n + 1))); }  // 0..n
    int rnd16() { return static_cast<int>(g.rng_.next() & 0xFFFF); }

    // --- map queries ---
    int owner(NodePos p) const { return w.owner(w.wrap(p.x, p.y)); }
    u16 buildingAt(NodePos p) const {
        u16 o = w.object(w.wrap(p.x, p.y));
        if ((o & 0xC000) != kObjectBuilding) return kNo;
        u16 id = o & 0x3FFF;
        return id < g.buildings_.size() && g.buildings_[id].used ? id : kNo;
    }
    u16 flagAt(NodePos p) const {
        auto f = net.flagAt(w.wrap(p.x, p.y));
        return f ? *f : kNo;
    }
    BuildQuality bq(NodePos p) const { return qualityOf(w.quality(w.wrap(p.x, p.y))); }
    NodePos step(NodePos p, int d) const { return w.neighbour(w.wrap(p.x, p.y), static_cast<Dir>(d % 6)); }
    const Building& b(u16 id) const { return g.buildings_[id]; }
    NodePos nodeOf(const Building& x) const { return {x.pos[0], x.pos[1]}; }
    bool finished(const Building& x) const { return x.used && x.finished; }
    // The original's "occupied/working" status bit.
    bool working(const Building& x) const {
        if (!finished(x)) return false;
        if (buildingType(x.type).military()) return x.occupied;
        return buildingType(x.type).category() == 2 || x.workerHome || x.productivity > 0;
    }
    bool military(int type) const { return buildingType(type).military(); }
    // A road may pass the node: passable, no road, no object (tree, stone,
    // building) on it (the game keeps this in the quality layer).
    // Someone can walk over the node (roads allowed).
    bool walkable(NodePos p) const {
        NodePos q = w.wrap(p.x, p.y);
        const u16 o = w.object(q);
        return nodePassable(w, q) && (o & 0xC000) != 0xC000 && (o & 0xC000) != 0x4000;
    }
    // The computer player keeps its roads off every object, decorations too:
    // the game's own test (the quality layer's impassable bit) is not kept
    // up to date in the port, and allowing decorations made it play worse.
    // The game's road searches: the node's quality bits 0x10 (impassable) and
    // 0x40 (a road, or an object in the way) clear.
    bool roadFree(NodePos p) const {
        NodePos q = w.wrap(p.x, p.y);
        return (w.quality(q) & 0x50) == 0;
    }

    // The hex rings 1..r around c, each node once (the game's ring walk).
    template <typename F>
    void rings(NodePos c, int r, F&& visit) const {
        NodePos p = w.wrap(c.x, c.y);
        for (int i = 1; i <= r; ++i) {
            p = step(p, kNorthWest);
            for (int d = 0; d < 6; ++d)
                for (int k = 0; k < i; ++k) {
                    p = step(p, d);
                    if (!visit(p, i)) return;
                }
        }
    }
    // Buildings of a type (or any, t < 0) on my land within rings 1..r.
    int countNear(int t, NodePos c, int r) const {
        int n = 0;
        rings(c, r, [&](NodePos p, int) {
            u16 id = buildingAt(p);
            if (id != kNo && owner(p) == me() && (t < 0 || b(id).type == t)) ++n;
            return true;
        });
        return n;
    }
    bool anyNear(int t, NodePos c, int r) const { return countNear(t, c, r) > 0; }
    // A build job (or a placement job of another building: as the game does) within d.
    bool jobNear(int t, NodePos c, int d) const {
        for (const ClassicJob& j : ai.jobs) {
            if (!j.used) continue;
            const bool match = (j.type == kBuild && j.f[kBld] == t) || (j.type == kPlace && j.f[kBld] != t);
            if (match && w.distance(c, {j.f[kX], j.f[kY]}) <= d) return true;
        }
        return false;
    }
    // Counts of my buildings: finished, under construction.
    int finishedCount(int t) const {
        int n = 0;
        for (const Building& x : g.buildings_) n += x.used && x.player == me() && x.type == t && x.finished;
        return n;
    }
    int count(int t) const {
        int n = 0;
        for (const Building& x : g.buildings_) n += x.used && x.player == me() && x.type == t;
        return n;
    }
    int sitesCount() const {
        int n = 0;
        for (const Building& x : g.buildings_) n += x.used && x.player == me() && !x.finished;
        return n;
    }
    int warehouses() const { return finishedCount(22) + finishedCount(23) + finishedCount(24); }
    int land() const {
        int n = 0;
        for (int y = 0; y < w.height(); ++y)
            for (int x = 0; x < w.width(); ++x) n += w.owner({x, y}) == me();
        return n;
    }
    // Wares of a type in all my storehouses.
    int stock(int ware) const {
        int n = 0;
        for (const Building& x : g.buildings_)
            if (finished(x) && x.player == me() && buildingType(x.type).category() == 2) n += x.stock.wares[static_cast<std::size_t>(ware)];
        return n;
    }
    std::optional<NodePos> hq(int player) const {
        for (const Building& x : g.buildings_)
            if (x.used && x.player == player && x.type == kBuildingHeadquarters) return nodeOf(x);
        return std::nullopt;
    }
    // The next finished warehouse of mine after building index `cursor` (round robin).
    u16 nextWarehouse(int cursor) const {
        const int n = static_cast<int>(g.buildings_.size());
        for (int k = 1; k <= n; ++k) {
            int i = (cursor + k) % std::max(1, n);
            const Building& x = g.buildings_[static_cast<std::size_t>(i)];
            if (finished(x) && x.player == me() && (x.type == 22 || x.type == 23 || x.type == 24)) return static_cast<u16>(i);
        }
        return kNo;
    }
    bool warehouseFlag(u16 flag) const {
        const Flag* f = net.flag(flag);
        if (!f) return false;
        u16 id = buildingAt(step(f->pos, kNorthWest));
        return id != kNo && finished(b(id)) && buildingType(b(id).type).category() == 2;
    }
    // Search along the roads from a flag (cost: road length + 1), cheapest first.
    template <typename F>
    void roadSearch(u16 start, int limit, F&& visit) const {
        std::vector<int> cost(net.flagCount(), 1 << 30);
        std::vector<bool> done(net.flagCount(), false);
        if (start >= cost.size()) return;
        cost[start] = 0;
        for (;;) {
            u16 best = kNo;
            for (std::size_t i = 0; i < cost.size(); ++i)
                if (!done[i] && cost[i] <= limit && (best == kNo || cost[i] < cost[best])) best = static_cast<u16>(i);
            if (best == kNo) return;
            done[best] = true;
            if (visit(best, cost[best])) return;
            const Flag* f = net.flag(best);
            if (!f) continue;
            for (int d = 0; d < 6; ++d) {
                u16 nb = f->neighbourFlag[static_cast<std::size_t>(d)], r = f->road[static_cast<std::size_t>(d)];
                if (nb == kNo || r == kNo || !net.road(r) || done[nb]) continue;
                int c = cost[best] + static_cast<int>(net.road(r)->nodes.size()) + 1;
                if (c < cost[nb]) cost[nb] = c;
            }
        }
    }
    // Road cost from a flag to the nearest finished warehouse, -1 if none within the limit.
    int warehouseDistance(u16 flag, int limit) const {
        int found = -1;
        roadSearch(flag, limit, [&](u16 f, int c) {
            if (warehouseFlag(f)) {
                found = c;
                return true;
            }
            return false;
        });
        return found;
    }

    // --- game actions ---
    u16 placeSite(NodePos p, int type) {
        if (owner(p) != me() || !g.buildingAllowed(me(), type) || !g.buildingFits(w.wrap(p.x, p.y), type)) return kNo;
        auto id = g.addBuilding(me(), w.wrap(p.x, p.y), type, false);
        return id ? *id : kNo;
    }
    u16 placeFlag(NodePos p) {
        if (owner(p) != me()) return kNo;
        auto id = net.addFlag(w.wrap(p.x, p.y), me());
        g.applyRoadSplits();
        return id ? *id : kNo;
    }
    // A road from flag `from` along `nodes` to flag `to` (nothing to do if they are neighbours).
    bool road(u16 from, u16 to, const std::vector<NodePos>& nodes) {
        const Flag* a = net.flag(from);
        const Flag* z = net.flag(to);
        if (!a || !z) return false;
        for (u16 nb : a->neighbourFlag)
            if (nb == to) return true;
        std::vector<Dir> steps;
        NodePos p = a->pos;
        std::vector<NodePos> path = nodes;
        path.push_back(z->pos);
        for (NodePos q : path) {
            int dir = -1;
            for (int d = 0; d < 6; ++d)
                if (step(p, d) == w.wrap(q.x, q.y)) dir = d;
            if (dir < 0) return false;
            steps.push_back(static_cast<Dir>(dir));
            p = w.wrap(q.x, q.y);
        }
        const std::size_t roadsBefore = net.roadCount();
        g.execute(cmd::BuildRoad{me(), a->pos, z->pos, RoadType::Normal, steps});
        const Flag* a2 = net.flag(from);
        if (!a2) return false;
        for (u16 nb : a2->neighbourFlag)
            if (nb == to) return true;
        return net.roadCount() > roadsBefore;
    }
    void destroy(NodePos p) { g.execute(cmd::DestroyBuilding{me(), w.wrap(p.x, p.y)}); }
    void removeFlag(u16 flag) {
        if (const Flag* f = net.flag(flag)) g.execute(cmd::RemoveFlag{me(), f->pos});
    }

    // --- jobs ---
    ClassicJob& job(u16 i) { return ai.jobs[i]; }
    static bool listAdd(std::vector<u16>& l, u16 v, std::size_t cap) {
        if (l.size() >= cap) return false;
        l.push_back(v);
        return true;
    }
    static void listRemove(std::vector<u16>& l, u16 v) {
        auto it = std::find(l.begin(), l.end(), v);
        if (it != l.end()) l.erase(it);
    }
    void rrAdd(u16 j) {
        if (!(job(j).flags & 4) && listAdd(ai.active_, j, 100)) job(j).flags |= 4;
    }
    void rrRemove(u16 j) {
        if (job(j).flags & 4) listRemove(ai.active_, j), job(j).flags &= static_cast<u8>(~4);
    }
    void killLater(u16 j) {
        if (std::find(ai.kill.begin(), ai.kill.end(), j) == ai.kill.end()) listAdd(ai.kill, j, 50);
    }
    // Adds a job (fields given); returns its index or kNo when all slots are used.
    u16 add(JobType type, std::initializer_list<s32> fields, u16 parent = kNo, int ownerModule = -1) {
        u16 slot = kNo;
        for (int i = 0; i < kMaxJobs; ++i)
            if (!ai.jobs[static_cast<std::size_t>(i)].used) {
                slot = static_cast<u16>(i);
                break;
            }
        if (slot == kNo) return kNo;
        ClassicJob& j = job(slot);
        j = ClassicJob{};
        j.used = true;
        j.type = type;
        std::size_t k = 0;
        for (s32 v : fields) j.f[k++] = v;
        j.owner = static_cast<s16>(ownerModule);
        j.parent = parent;
        if (parent == kNo) {
            listAdd(ai.roots, slot, 100);
        } else {
            j.sibling = job(parent).child;
            job(parent).child = slot;
        }
        listAdd(ai.pending, slot, 50);
        return slot;
    }
    void remove(u16 j) {
        if (!job(j).used) return;
        while (job(j).child != kNo) remove(job(j).child);
        const u16 parent = job(j).parent;
        if (parent == kNo) {
            listRemove(ai.roots, j);
        } else {
            u16* link = &job(parent).child;
            while (*link != kNo && *link != j) link = &job(*link).sibling;
            if (*link == j) *link = job(j).sibling;
        }
        listRemove(ai.pending, j);
        rrRemove(j);
        listRemove(ai.kill, j);
        job(j) = ClassicJob{};
    }
    u16 childOfType(u16 j, int type) {
        for (u16 c = job(j).child; c != kNo; c = job(c).sibling)
            if (job(c).type == type) return c;
        return kNo;
    }
    void report(u16 j, int code, s32 arg) {
        const int ownerModule = job(j).owner;
        if (ownerModule < 0) return;
        childDone(ownerModule, job(j).parent, j, code, arg);
    }
    int commit(u16 j) {
        if (j == kNo || !job(j).used) return 0;
        switch (job(j).handler) {
            case kRunSite: return commitSite(j);
            case kRunConnect: return commitConnect(j);
            case kRunPlace: return commitPlace(j);
            case kRunBuild: return commit(childOfType(j, kPlace));
            default: return 0;
        }
    }

    // --- dispatch ---
    void start(u16 j) {
        ClassicJob& x = job(j);
        x.flags |= 1;
        x.handler = static_cast<s16>(kHandler[x.type]);
        switch (x.type) {
            case kWait: rrAdd(j); break;
            case kSite: x.flags |= 2, rrAdd(j); break;
            case kConnect:
                if (connectStillMine(j)) rrAdd(j);
                break;
            case kShortcut: rrAdd(j); break;
            case kPlace: startPlace(j); break;
            case kExpand: rrAdd(j); break;
            case kTarget: rrAdd(j); break;
            case kBuild: startBuild(j); break;
            case kMacro: rrAdd(j); break;
            default: remove(j); break;
        }
    }
    void continueJob(u16 j) {
        switch (job(j).type) {
            case kWait:
                rrRemove(j);
                job(j).flags |= 8;
                report(j, 100, 0);
                break;
            case kSite: continueSite(j); break;
            case kConnect: continueConnect(j); break;
            case kShortcut: continueShortcut(j); break;
            case kExpand: continueExpand(j); break;
            case kTarget: continueTarget(j); break;
            case kBuild: continueBuild(j); break;
            case kMacro: continueMacro(j); break;
            default: break;
        }
    }
    void childDone(int runner, u16 parent, u16 child, int code, s32 arg) {
        if (parent == kNo || !job(parent).used) return;
        switch (runner) {
            case kRunSite: siteChildDone(parent, child, code); break;
            case kRunPlace: placeChildDone(parent, child, code, arg); break;
            case kRunExpand: expandChildDone(parent, child, code, arg); break;
            case kRunBuild: buildChildDone(parent, code, arg); break;
            case kRunMacro: macroChildDone(parent, code); break;
            default: break;
        }
    }

    // --- type 1: find a building site (spiral of 11 rings) ---
    bool militarySiteOk(NodePos p) const {
        bool ok = true;
        rings(p, 4, [&](NodePos q, int) {
            u16 id = buildingAt(q);
            if (id == kNo) return true;
            const Building& x = b(id);
            if (military(x.type) && (x.player == me() || x.finished)) ok = false;
            if (x.type == kBuildingHeadquarters) ok = false;
            return ok;
        });
        return ok;
    }
    bool anyMilitaryNear(NodePos p, int r) const {
        bool found = false;
        rings(p, r, [&](NodePos q, int) {
            u16 id = buildingAt(q);
            if (id != kNo && military(b(id).type)) found = true;
            return !found;
        });
        return found;
    }
    int mineAmount(NodePos p, int kind) const {
        int n = 0;
        auto add = [&](NodePos q) {
            u8 r = w.resources(w.wrap(q.x, q.y));
            if ((r & 0xE0) == 0x40 && (r & 0x18) == kind) n += r & 7;
        };
        add(p);
        rings(p, 2, [&](NodePos q, int) {
            add(q);
            return true;
        });
        return n;
    }
    bool siteOk(const ClassicJob& x, NodePos p) const {
        const int t = x.f[kBld];
        if (owner(p) != me()) return false;
        if (military(t)) {
            if (!militarySiteOk(p) || g.inBarrier(p)) return false;  // the mission's barriers
            if ((t == 25 || t == 26) && anyMilitaryNear(p, P(2))) return false;
        }
        const BuildQuality q = bq(p);
        switch (x.f[4]) {
            case 1: if (q < BuildQuality::Hut || q == BuildQuality::Mine) return false; break;
            case 2: if (q < BuildQuality::House || q == BuildQuality::Mine) return false; break;
            case 4: if (q != BuildQuality::Castle) return false; break;
            case 3:
                if (q != BuildQuality::Mine || mineAmount(p, mineResource(t)) < P(8)) return false;
                break;
            default: return false;
        }
        if (kKeepClear[static_cast<std::size_t>(t)] && countNear(-1, p, kKeepClear[static_cast<std::size_t>(t)]) > 0) return false;
        if (kSameTypeSpacing[static_cast<std::size_t>(t)] && anyNear(t, p, kSameTypeSpacing[static_cast<std::size_t>(t)])) return false;
        if (!military(t) && t != 31 && t != 22) {
            bool ok = true;
            rings(p, 3, [&](NodePos n, int ring) {
                u16 id = buildingAt(n);
                if (id != kNo && owner(n) == me() && kKeepClear[static_cast<std::size_t>(b(id).type)] >= ring) ok = false;
                return ok;
            });
            if (!ok) return false;
        }
        return g.buildingAllowed(me(), t);
    }
    // Next candidate of the spiral; false when the 11 rings are used up.
    bool advance(ClassicJob& x) {
        int& r = x.f[7];
        int& d = x.f[8];
        int& s = x.f[9];
        NodePos c{x.f[5], x.f[6]};
        if (r == 0) {
            r = 1, d = 0, s = 0;
            c = step(c, kNorthWest);
        } else {
            c = step(c, d);
            if (++s == r) {
                s = 0;
                if (++d == 6) {
                    if (++r == 12) return false;
                    c = step(c, kNorthWest);
                    d = 0;
                }
            }
        }
        x.f[5] = c.x, x.f[6] = c.y;
        return true;
    }
    void continueSite(u16 j) {
        for (int k = 0; k < P(0); ++k) {
            ClassicJob& x = job(j);
            NodePos c{x.f[5], x.f[6]};
            if (x.f[10]) {
                x.f[10] = 0;
            } else if (siteOk(x, c)) {
                x.f[3] = 1;
                NodePos fl = step(c, kSouthEast);
                if (owner(fl) == me()) {
                    rrRemove(j);
                    add(kConnect, {fl.x, fl.y, 0, x.f[kBld]}, j, kRunSite);
                    job(j).flags |= 2;
                    return;
                }
            }
            if (!advance(job(j))) {
                job(j).flags |= 8;
                report(j, 0, 0);
                return;
            }
        }
    }
    void siteChildDone(u16 j, u16 child, int code) {
        if (code) {
            job(j).flags |= 8;
            report(j, code, pack({job(j).f[5], job(j).f[6]}));
        } else {
            job(j).f[10] = 1;
            rrAdd(j);
            killLater(child);
        }
    }
    int commitSite(u16 j) {
        const ClassicJob& x = job(j);
        NodePos c{x.f[5], x.f[6]};
        if (owner(c) != me()) return 0;
        if (military(x.f[kBld]) && !militarySiteOk(c)) return 0;
        return placeSite(c, x.f[kBld]) != kNo ? 100 : 0;
    }

    // --- type 2: connect a flag to the road network ---
    bool connectStillMine(u16 j) {
        if (owner({job(j).f[0], job(j).f[1]}) == me()) return true;
        if (job(j).parent != kNo) report(j, 0, 0);
        remove(j);
        return false;
    }
    void clearMarks() { marks.assign(static_cast<std::size_t>(w.width() * w.height()), 0); }
    u8& mark(NodePos p) {
        NodePos q = w.wrap(p.x, p.y);
        return marks[static_cast<std::size_t>(q.y * w.width() + q.x)];
    }
    u16 bestFlag = kNo;
    int bestLen = 0;
    // From the flag: a search of up to `depth` steps for the flag that is
    // closest and has the shortest road trip to a warehouse.
    bool searchFlag(NodePos start, int depth) {
        if (owner(start) != me()) return false;
        const int region = owner(start);
        mark(start) = static_cast<u8>(depth);
        std::vector<NodePos> frontier{w.wrap(start.x, start.y)};
        bestFlag = kNo;
        int bestScore = 0;
        for (int k = 1; k < depth; ++k) {
            std::vector<NodePos> next;
            for (NodePos n : frontier) {
                NodePos q = step(n, kNorthWest);
                for (int i = 0; i < 6; ++i) {
                    q = step(q, i);
                    if (mark(q)) continue;
                    const u16 f = flagAt(q);
                    if (f == kNo) {
                        if (!landStepPossible(w, n, static_cast<Dir>((i + 5) % 6))) {
                            mark(q) = 255;
                            continue;
                        }
                        if (!roadFree(q) || owner(q) != region) {
                            mark(q) = 255;
                            continue;
                        }
                    } else {
                        mark(q) = static_cast<u8>(depth - k);
                        int dist = warehouseDistance(f, 200);
                        if (dist >= 0 && 1000 - 2 * k - dist > bestScore) bestScore = 1000 - 2 * k - dist, bestFlag = f, bestLen = k;
                    }
                    mark(q) = static_cast<u8>(depth - k);
                    next.push_back(q);
                    if (next.size() >= 1000) return false;
                }
            }
            if (next.empty()) break;
            frontier = std::move(next);
        }
        return bestFlag != kNo;
    }
    bool planConnect(u16 j) {
        const ClassicJob& x = job(j);
        clearMarks();
        NodePos fl{x.f[0], x.f[1]};
        if (x.f[2] == 0) {
            NodePos bn = step(fl, kNorthWest);
            mark(bn) = 255;
            if (buildingType(x.f[3]).size() == 4)
                for (int d : {kWest, kNorthWest, kNorthEast}) mark(step(bn, d)) = 255;
        }
        return searchFlag(fl, P(4));
    }
    // From the found flag back towards `target` along the search's marks,
    // placing a flag every few nodes; roads are built segment by segment.
    bool buildBack(u16 from, NodePos target, u16 targetFlag, int steps) {
        const Flag* f = net.flag(from);
        if (!f) return false;
        NodePos p = f->pos;
        int v = mark(p) + 1;
        std::vector<NodePos> nodes;
        for (int s = 0; s < steps - 1; ++s) {
            NodePos q = step(p, kNorthWest), found{-1, -1};
            for (int i = 0; i < 6; ++i) {
                q = step(q, i);
                if (found.x < 0 && mark(q) == v) found = q;
            }
            if (found.x < 0) return false;
            if (w.wrap(found.x, found.y) == w.wrap(target.x, target.y)) break;
            const u16 fq = flagAt(found);
            if (fq != kNo) {
                if (!road(from, fq, nodes)) return false;
                from = fq, nodes.clear();
            } else if (static_cast<int>(nodes.size()) > P(6) - 2 && flagAllowed(w, w.wrap(found.x, found.y))) {
                const u16 fn = placeFlag(found);
                if (fn == kNo) {
                    nodes.push_back(found);
                } else {
                    if (!road(from, fn, nodes)) return false;
                    from = fn, nodes.clear();
                }
            } else {
                nodes.push_back(found);
            }
            p = found;
            ++v;
        }
        return road(from, targetFlag, nodes);
    }
    void continueConnect(u16 j) {
        rrRemove(j);
        if (!connectStillMine(j)) return;
        job(j).flags |= 8;
        NodePos fl{job(j).f[0], job(j).f[1]};
        const int r = owner(fl) == me() && (flagAt(fl) != kNo || planConnect(j)) ? 100 : 0;
        if (job(j).parent != kNo) {
            report(j, r, 0);
        } else {
            if (r) commitConnect(j);
            remove(j);
        }
    }
    int commitConnect(u16 j) {
        NodePos fl{job(j).f[0], job(j).f[1]};
        if (owner(fl) != me() || !planConnect(j)) return 0;
        const u16 f0 = flagAt(fl);
        if (f0 == kNo) return 0;
        if (job(j).f[2] == 0)
            for (u16 nb : net.flag(f0)->neighbourFlag)
                if (nb != kNo) return 100;
        return buildBack(bestFlag, fl, f0, bestLen) ? 100 : 0;
    }

    // --- type 3: a road between two flags of mine ---
    void continueShortcut(u16 j) {
        rrRemove(j);
        job(j).flags |= 8;
        const Flag* a = net.flag(static_cast<u16>(job(j).f[0]));
        const Flag* z = net.flag(static_cast<u16>(job(j).f[1]));
        if (a && z && owner(a->pos) == me() && owner(z->pos) == me()) {
            const NodePos target = z->pos;
            const int depth = std::clamp(job(j).f[2], 2, 250);
            clearMarks();
            mark(a->pos) = static_cast<u8>(depth);
            std::vector<NodePos> frontier{a->pos};
            bool found = false;
            for (int k = 1; k < depth && !found; ++k) {
                std::vector<NodePos> next;
                for (NodePos n : frontier) {
                    NodePos q = step(n, kNorthWest);
                    for (int i = 0; i < 6 && !found; ++i) {
                        q = step(q, i);
                        if (mark(q)) continue;
                        if (q == target) {
                            mark(q) = static_cast<u8>(depth - k);
                            found = true;
                        } else if (owner(q) != me() || (flagAt(q) == kNo && !roadFree(q))) {
                            mark(q) = 255;
                        } else {
                            mark(q) = static_cast<u8>(depth - k);
                            next.push_back(q);
                        }
                    }
                }
                frontier = std::move(next);
            }
            if (found) buildBack(static_cast<u16>(job(j).f[1]), a->pos, static_cast<u16>(job(j).f[0]), depth - mark(target));
        }
        report(j, 0, 0);  // the game always reports failure here
        remove(j);
    }

    // --- type 4: plan a site and its road ---
    void startPlace(u16 j) {
        ClassicJob& x = job(j);
        x.flags |= 2;
        const s32 bld = x.f[0], px = x.f[1], py = x.f[2];
        add(kSite, {bld, px, py, 0, buildingType(bld).size(), px, py, 0, 0, 0, 0}, j, kRunPlace);
        add(kWait, {0, 1, px, py}, j, kRunPlace);
    }
    void placeChildDone(u16 j, u16 child, int code, s32 arg) {
        ClassicJob& x = job(j);
        if (job(child).type == kWait) {
            if (code) x.f[4] |= 2;
        } else {
            if (code) x.f[4] |= 1;
            x.f[6] = arg;
        }
        if (++x.f[5] == 2) {
            x.flags |= 8;
            if (x.f[4] == 3) report(j, 100, x.f[6]);
            else report(j, 0, x.f[4]);
        }
    }
    int commitPlace(u16 j) {
        u16 c1 = childOfType(j, kSite);
        if (c1 == kNo) return 0;
        int r = commit(c1);
        if (r) r = commit(childOfType(c1, kConnect));
        return r;
    }

    // --- type 7: build a building near a node (retries) ---
    void startBuild(u16 j) {
        job(j).flags |= 2;
        const ClassicJob& x = job(j);
        add(kPlace, {x.f[0], x.f[1], x.f[2], x.f[3], 0, 0, 0}, j, kRunBuild);
    }
    void buildChildDone(u16 j, int code, s32 arg) {
        rrAdd(j);
        job(j).f[4] = code == 100 ? 2 : (arg & 1) ? 8 : 4;
    }
    void continueBuild(u16 j) {
        rrRemove(j);
        const bool ok = (job(j).f[4] & 2) && commit(childOfType(j, kPlace)) == 100;
        if (!ok && !(job(j).f[4] & 4) && ++job(j).f[5] != 5) {
            startBuild(j);
            return;
        }
        report(j, ok ? 100 : 0, 0);
        killLater(j);
    }
    void order(int bld, NodePos p, int param, u16 parent = kNo, int ownerModule = -1) {
        add(kBuild, {bld, p.x, p.y, param, 0, 0}, parent, ownerModule);
    }

    // --- type 5: push the border towards a node ---
    // Military strength of the others within r.
    int enemyStrength(NodePos p, int r) const {
        int n = 0;
        const u8 land = g.landAt(w.wrap(p.x, p.y));  // the game floods within one land region
        for (const Building& x : g.buildings_) {
            if (!x.used || g.friends(x.player, me()) || w.distance(nodeOf(x), p) > r) continue;
            if (g.landAt(nodeOf(x)) != land) continue;
            switch (x.type) {
                case 24: n += 12; break;
                case 25: n += 1; break;
                case 26: n += 2; break;
                case 27: n += 4; break;
                case 28: n += 6; break;
                case 31: n += 2; break;
                default: break;
            }
        }
        return n;
    }
    // From the target, the best flag of mine (close and well connected),
    // then the last node of my land on the way from it to the target.
    bool workNode(u16 j) {
        ClassicJob& x = job(j);
        const NodePos target{x.f[0], x.f[1]};
        const int depth = 40;
        clearMarks();
        mark(target) = static_cast<u8>(depth);
        std::vector<NodePos> frontier{w.wrap(target.x, target.y)};
        u16 best = kNo;
        int bestScore = 0;
        for (int k = 1; k < depth - 1; ++k) {
            std::vector<NodePos> next;
            for (NodePos n : frontier) {
                NodePos q = step(n, kNorthWest);
                for (int i = 0; i < 6; ++i) {
                    q = step(q, i);
                    if (mark(q)) continue;
                    const u16 f = flagAt(q);
                    if (f == kNo) {
                        if (!landStepPossible(w, n, static_cast<Dir>((i + 5) % 6)) || !walkable(q)) {
                            mark(q) = 255;
                            continue;
                        }
                    } else if (owner(q) == me()) {
                        int r = warehouseDistance(f, 50);
                        if (r >= 0 && 1000 - 2 * k - r > bestScore) bestScore = 1000 - 2 * k - r, best = f;
                    }
                    mark(q) = static_cast<u8>(depth - k);
                    next.push_back(q);
                    if (next.size() >= 1000) return false;
                }
            }
            if (next.empty()) break;
            frontier = std::move(next);
        }
        if (best == kNo) return false;
        NodePos p = net.flag(best)->pos;
        int m = mark(p) + 1;
        for (int guard = 0; guard < 64; ++guard) {
            x.f[3] = p.x, x.f[4] = p.y;
            NodePos q = step(p, kNorthWest), found{-1, -1};
            for (int i = 0; i < 6; ++i) {
                q = step(q, i);
                if (found.x < 0 && mark(q) == m) found = q;
            }
            if (found.x < 0) return false;
            if (owner(found) != me()) return true;
            p = found;
            ++m;
        }
        return false;
    }
    void continueExpand(u16 j) {
        ClassicJob& x = job(j);
        if (owner({x.f[0], x.f[1]}) == me()) {
            remove(j);
            return;
        }
        if (x.f[2] == 2) {
            const u16 id = buildingAt({x.f[3], x.f[4]});
            if (id == static_cast<u16>(x.f[5])) {
                if (finished(b(id)) && b(id).occupied) x.f[2] = 0;
                return;
            }
            x.f[2] = 3;
        }
        if (x.f[2] != 3 && workNode(j)) {
            const NodePos n{job(j).f[3], job(j).f[4]};
            int t = 25;
            if (enemyStrength(n, 30) > 8 || rnd(100) > 25) t = rnd(100) <= 20 ? 27 : 26;
            add(kPlace, {t, n.x, n.y, 12, 0, 0, 0}, j, kRunExpand);
            job(j).f[2] = 1;
            rrRemove(j);
            return;
        }
        remove(j);
    }
    void expandChildDone(u16 j, u16 child, int code, s32 arg) {
        rrAdd(j);
        if (code == 100 && commit(child) == 100) {
            const NodePos site = unpack(arg);
            job(j).f[2] = 2, job(j).f[3] = site.x, job(j).f[4] = site.y;
            const u16 id = buildingAt(site);
            job(j).f[5] = id;
            if (id == kNo) job(j).f[2] = 3;
        } else {
            job(j).f[2] = 3;
        }
    }

    // --- type 6: choose where to expand ---
    void continueTarget(u16 j) {
        const ClassicJob x = job(j);
        const NodePos origin{x.f[0], x.f[1]};
        if (x.f[2] == 9) {
            const int radius = x.f[4] ? x.f[4] : P(166);
            clearMarks();
            mark(origin) = 1;
            const u8 land = g.landAt(w.wrap(origin.x, origin.y));
            std::vector<NodePos> found, frontier{w.wrap(origin.x, origin.y)};
            for (int k = 1; k <= radius && found.size() < 20 && !frontier.empty(); ++k) {
                std::vector<NodePos> next;
                for (NodePos n : frontier) {
                    NodePos q = step(n, kNorthWest);
                    for (int i = 0; i < 6 && found.size() < 20; ++i) {
                        q = step(q, i);
                        if (mark(q)) continue;
                        if (g.landAt(q) != land) {  // the game's flood stays in the origin's region
                            mark(q) = 1;
                            continue;
                        }
                        const BuildQuality b = bq(q);
                        if (owner(q) == me() || b < BuildQuality::Hut || b == BuildQuality::Mine) {
                            mark(q) = 1;
                            next.push_back(q);
                            continue;
                        }
                        mark(q) = 255;
                        found.push_back(q);
                        rings(q, 3, [&](NodePos r, int) {
                            if (!mark(r)) mark(r) = 255;
                            return true;
                        });
                    }
                }
                frontier = std::move(next);
            }
            if (!found.empty()) {
                const NodePos t = found[static_cast<std::size_t>(rnd(static_cast<int>(found.size()) - 1))];
                add(kExpand, {t.x, t.y, 0, 0, 0, 0});
            }
        } else if (x.f[2] >= 0 && x.f[2] <= 2) {
            const int sx = origin.x >> 3, sy = origin.y >> 3, R = P(186);
            int best = 0, bx = 0, by = 0;
            for (int dy = -R; dy <= R; ++dy)
                for (int dx = -R; dx <= R; ++dx) {
                    const int cx = sx + dx, cy = sy + dy;
                    if (cx < 0 || cy < 0 || cx >= map.w || cy >= map.h) continue;
                    if (owner({8 * cx + 4, 8 * cy + 4}) == me()) continue;
                    if (g.landAt(w.wrap(8 * cx + 4, 8 * cy + 4)) != g.landAt(w.wrap(origin.x, origin.y))) continue;  // same continent
                    const ClassicMapCell& c = map.at(cx, cy);
                    const int v = x.f[2] == 0 ? c.gold : x.f[2] == 1 ? c.iron : c.coal;
                    int score = 0;
                    if (v > 10 && rnd(100) < 75) score = v + 100 - std::abs(dy) - std::abs(dx);
                    if (score > best) best = score, bx = cx, by = cy;
                }
            if (best > 0) add(kExpand, {8 * bx + 4, 8 * by + 4, 0, 0, 0, 0});
        }
        remove(j);
    }

    // --- type 8: a building programme ---
    void macroStep(u16 j) {
        ClassicJob& x = job(j);
        const int macro = x.f[0], variant = x.f[4] & 0xFF;
        const bool trees = (x.f[4] & 0x100) != 0;
        auto C = [&] { return NodePos{job(j).f[8], job(j).f[9]}; };
        auto setC = [&](NodePos p) { job(j).f[8] = p.x, job(j).f[9] = p.y; };
        auto S = [&] { return NodePos{job(j).f[10], job(j).f[11]}; };
        auto save = [&] { job(j).f[10] = job(j).f[8], job(j).f[11] = job(j).f[9]; };
        auto child = [&](int t, int r) { order(t, C(), r, j, kRunMacro); };
        auto independent = [&](int t, int r) { order(t, C(), r); };
        auto done = [&] { killLater(j); };
        const int stepNo = x.f[6];
        x.f[7] = 0;
        switch (macro) {
            case 0:  // wood
                if (stepNo == 0) child(5, 16);
                else if (stepNo == 1) save(), child(0, 16);
                else if (stepNo == 2) setC(S()), child(0, 16);
                else {
                    setC(S());
                    if (!anyNear(1, C(), 12)) independent(1, 8);
                    done();
                }
                break;
            case 1:  // stone
                if (stepNo == 0) child(variant == 1 ? 21 : 2, variant == 1 ? 8 : 12);
                else {
                    if (variant == 1) requestAdd(5, C(), false);
                    done();
                }
                break;
            case 2:  // weapons
            case 3:  // tools
                if (stepNo == 0) child(19, 16);
                else if (stepNo == 1) save(), child(12, 16);
                else if (stepNo == 2) {
                    if (macro == 2) {
                        child(14, 16);
                        const NodePos smelter = C();
                        setC(S());
                        independent(20, 16);
                        job(j).f[10] = smelter.x, job(j).f[11] = smelter.y;
                    } else {
                        child(13, 16);
                    }
                } else {
                    if (macro == 2) {
                        if (rnd(100) < P(310)) independent(26, 20);
                        if (count(17) <= (count(14) + 1) / 2 && (count(17) == 0 || stock(10) < 30)) requestAdd(6, S(), false);
                    } else {
                        if (rnd(100) < P(312)) independent(26, 20);
                        setC(S());
                        independent(20, 16);
                    }
                    done();
                }
                break;
            case 4:  // gold
                if (stepNo == 0) child(18, 16);
                else if (stepNo == 1) {
                    if (rnd(100) < P(314)) independent(26, 20);
                    save();
                    child(15, 24);
                } else {
                    if (rnd(100) < P(316)) independent(27, 15);
                    setC(S());
                    independent(20, 25);
                    done();
                }
                break;
            case 5:  // food
                if (variant == 2) {
                    if (stepNo == 0) child(3, 10);
                    else done();
                } else if (stepNo == 0) {
                    child(6, 16);
                } else if (stepNo == 1) {
                    if (trees) independent(0, 8);
                    child(variant == 0 ? 10 : 7, 24);
                    independent(6, 16);
                } else if (stepNo == 2) {
                    if (variant == 0) child(11, 16);
                    else independent(30, 16), child(9, 16);
                } else {
                    if (variant == 0) independent(30, 16);
                    done();
                }
                break;
            case 6:  // beer
                if (stepNo == 0) child(6, 16);
                else if (stepNo == 1) {
                    if (trees) independent(0, 8);
                    child(17, 24);
                } else {
                    independent(6, 16);
                    independent(30, 12);
                    done();
                }
                break;
            case 7:  // coal
                if (stepNo == 0) child(20, 20);
                else done();
                break;
            case 8:  // donkeys
                if (stepNo == 0) child(8, 16);
                else {
                    save();
                    independent(6, 16);
                    if (trees) independent(0, 6);
                    independent(6, 16);
                    independent(30, 12);
                    done();
                }
                break;
            default: done(); break;
        }
    }
    void continueMacro(u16 j) {
        ClassicJob& x = job(j);
        if (x.f[7] != 0) {
            if (--x.f[7] == 0) macroStep(j);
        } else if (x.f[5] != 1) {
            macroStep(j);
            job(j).f[5] = 1;
        }
    }
    void macroChildDone(u16 j, int code) {
        if (code) {
            // Where the building went: the build job's placement's site search.
            u16 c7 = childOfType(j, kBuild);
            u16 c4 = c7 == kNo ? kNo : childOfType(c7, kPlace);
            u16 c1 = c4 == kNo ? kNo : childOfType(c4, kSite);
            if (c1 != kNo) job(j).f[8] = job(c1).f[5], job(j).f[9] = job(c1).f[6];
            ++job(j).f[6];
            if (job(j).f[7] == 0) macroStep(j);
        } else {
            requestAdd(job(j).f[0], {job(j).f[1], job(j).f[2]}, true);
            killLater(j);
        }
    }

    // --- the stock manager's requests (what building programmes are wanted, and where) ---
    int requestAdd(int c, NodePos p, bool clear) {
        auto& m = ai.stock;
        if (m.queued[static_cast<std::size_t>(c)] >= 10) return 255;
        for (auto& s : m.slots)
            if (s.cat == 0xFF) {
                s = {static_cast<u8>(c), static_cast<s16>(p.x), static_cast<s16>(p.y)};
                ++m.queued[static_cast<std::size_t>(c)];
                m.timer[static_cast<std::size_t>(c)] = P(136);
                if (clear) m.cooldown[static_cast<std::size_t>(c)] = 0;
                return 0;
            }
        return 255;
    }
    void requestDrop(int c) {
        auto& m = ai.stock;
        for (auto& s : m.slots)
            if (s.cat == c) {
                s.cat = 0xFF;
                --m.queued[static_cast<std::size_t>(c)];
                return;
            }
    }
    bool requestTake(int c, NodePos p) {
        auto& m = ai.stock;
        const auto k = static_cast<std::size_t>(c);
        if (m.queued[k] == 0 || m.cooldown[k] != 0) return false;
        if (c != 0 && c != 4 && sitesCount() >= land() / std::max(1, P(38))) return false;
        int best = -1;
        std::int64_t bestD = std::int64_t{1} << 40;
        for (std::size_t i = 0; i < m.slots.size(); ++i) {
            const auto& s = m.slots[i];
            if (s.cat != c) continue;
            if (s.x == -1) {
                best = static_cast<int>(i), bestD = 0;
                break;
            }
            const std::int64_t dx = s.x - p.x, dy = s.y - p.y, d = dx * dx + dy * dy;
            if (d < bestD) best = static_cast<int>(i), bestD = d;
        }
        if (best < 0 || bestD > (c == 6 ? 900 : 625)) return false;
        m.slots[static_cast<std::size_t>(best)].cat = 0xFF;
        m.cooldown[k] = P(138 + 2 * c);
        if (c == 2 || c == 3 || c == 4) requestAdd(7, p, false), requestAdd(5, p, false);
        if (c == 7) requestAdd(5, p, false);
        --m.queued[k];
        return true;
    }

    // --- the planners, every 40 steps ---
    void planExpansion() {
        auto& m = ai.expansion;
        ++m.counter;
        const int periodA = warehouses() >= 5 ? P(170) : P(168);
        if (m.counter % std::max(1, P(164)) == 0)
            if (auto h = hq(me())) add(kTarget, {h->x, h->y, 9, 0, 0});
        if (m.counter % std::max(1, periodA) == 0) {
            u16 a = nextWarehouse(m.warehouseA);
            if (a != kNo) {
                m.warehouseA = a;
                if (b(a).type != kBuildingHeadquarters) add(kTarget, {b(a).pos[0], b(a).pos[1], 9, 0, P(172)});
            }
        }
        if (m.counter % std::max(1, P(178)) == 0) {
            u16 c = nextWarehouse(m.warehouseB);
            if (c != kNo) {
                m.warehouseB = c;
                int r = rnd(100) - P(180), mode = -1;
                if (r <= 0) mode = 0;
                else if ((r -= P(182)) <= 0) mode = 1;
                else if (r - P(184) <= 0) mode = 2;
                if (mode >= 0) add(kTarget, {b(c).pos[0], b(c).pos[1], mode, 0, 0});
            }
        }
    }
    void maintainRoads() {
        auto& m = ai.roads;
        if (++m.counter < 3) return;
        m.counter = 0;
        // The next flag of mine.
        const int n = static_cast<int>(net.flagCount());
        u16 F = kNo;
        for (int k = 1; k <= n; ++k) {
            int i = ((m.flag == kNo ? -1 : m.flag) + k) % std::max(1, n);
            const Flag* f = net.flag(static_cast<u16>(i));
            if (f && f->player == me()) {
                F = static_cast<u16>(i);
                break;
            }
        }
        m.flag = F;
        if (F == kNo) return;
        const Flag fl = *net.flag(F);
        const u16 B = buildingAt(step(fl.pos, kNorthWest));
        if (B != kNo && working(b(B))) {
            const Building& x = b(B);
            const NodePos bn = nodeOf(x);
            if (x.exhausted) {
                const int t = x.type;
                destroy(bn);
                if (u16 f = flagAt(step(bn, kSouthEast)); f != kNo) removeFlag(f);
                if (t >= 18 && t <= 21) order(t, bn, 15);
                if (t == 3 && rnd(100) > 50) requestAdd(5, bn, false);
                return;
            }
            if (x.type == 0 && x.productivity <= 30) {
                int trees = 0;
                rings(bn, 6, [&](NodePos p, int) {
                    trees += (w.object(p) & 0xFC00) == 0xC400;
                    return true;
                });
                if (trees == 0 && countNear(1, bn, 8) == 0) {
                    destroy(bn);
                    if (u16 f = flagAt(step(bn, kSouthEast)); f != kNo) removeFlag(f);
                    return;
                }
            }
        }
        if (B == kNo) {
            int roads = 0;
            for (u16 r : fl.neighbourFlag) roads += r != kNo;
            if (roads < 2) {
                removeFlag(F);
                return;
            }
        }
        // Long way round by road: a shortcut; no warehouse in reach: a connection.
        u16 best = kNo;
        int gain = 0, allowed = 0;
        bool reach = false;
        const bool warehouse = warehouseFlag(F);
        const int limit = warehouse ? P(16) : P(10), minCost = warehouse ? P(18) : P(12), div = std::max(1, warehouse ? P(20) : P(14));
        roadSearch(F, limit, [&](u16 f, int cost) {
            if (!warehouse && !reach && warehouseFlag(f)) reach = true;
            if (cost >= minCost) {
                const Flag* q = net.flag(f);
                const int d = w.distance(q->pos, fl.pos), qd = cost / div;
                if (d <= qd && qd - d > gain) best = f, gain = qd - d, allowed = d + d / 2;
            }
            return false;
        });
        if (!warehouse && !reach) add(kConnect, {fl.pos.x, fl.pos.y, 1, 0});
        if (best != kNo) add(kShortcut, {F, best, allowed});
    }
    void planStorehouses() {
        auto& m = ai.storehouses;
        if (++m.counter < 5) return;
        m.counter = 0;
        if (count(22) - finishedCount(22) >= 2 || map.w == 0) return;
        if (++m.cx == map.w) {
            m.cx = 0;
            if (++m.cy == map.h) m.cy = 0;
        }
        const NodePos c{8 * m.cx + 4, 8 * m.cy + 4};
        if (owner(c) != me()) return;
        u16 f = kNo;
        rings(c, 5, [&](NodePos p, int) {
            u16 q = flagAt(p);
            if (q != kNo && net.flag(q)->player == me()) f = q;
            return f == kNo;
        });
        if (f == kNo) return;
        const NodePos fp = net.flag(f)->pos;
        const ClassicMapCell& cell = map.at(m.cx, m.cy);
        if (cell.buildable >= 40 && !jobNear(22, fp, P(174)) && !anyNear(22, fp, P(174) - 5)) {
            order(22, fp, 6);
            if (cell.buildable >= 75 && rnd(100) < P(176))
                for (int t : {5, 0, 1, 0}) order(t, fp, 8);
        }
    }
    bool veto() { return rnd(100) < P(336); }
    void macro(int c, NodePos p, int param) { add(kMacro, {c, p.x, p.y, 100, param, 0, 0, 0, p.x, p.y, p.x, p.y}); }
    bool planEconomyCell() {
        auto& m = ai.economy;
        if (map.w == 0) return false;
        if (++m.cx == map.w) {
            m.cx = 0;
            if (++m.cy == map.h) m.cy = 0;
        }
        const NodePos c{8 * m.cx + 4, 8 * m.cy + 4};
        if (owner(c) != me()) return false;
        const ClassicMapCell& cell = map.at(m.cx, m.cy);
        auto& q = ai.stock.queued;
        const int treeFlag = cell.trees > 10 ? 0x100 : 0;
        if (cell.buildable >= 25 && cell.trees < 80 && cell.large >= 1 && ++m.big >= rnd(10) + 20) {
            m.big = 0;
            if (q[6] + q[8] + q[5] && veto()) return false;
            if (requestTake(6, c)) return macro(6, c, 0), true;
            if (requestTake(8, c)) return macro(8, c, treeFlag), true;
            if (requestTake(5, c)) return macro(5, c, treeFlag | (rnd(100) > 50 ? 1 : 0)), true;
        }
        if (cell.buildable >= 25 && rnd(100) < 5 && !anyNear(5, c, 5) && !jobNear(5, c, 5)) {
            if (q[0] && veto()) return false;
            if (requestTake(0, c)) return macro(0, c, 0), true;
        }
        if (cell.gold >= 8 && !jobNear(18, c, 4) && countNear(18, c, 5) < 2) {
            if (q[4] && veto()) return false;
            if (requestTake(4, c)) return macro(4, c, 2), true;
        }
        if (cell.iron >= 8 && rnd(100) > 30 && !jobNear(19, c, 4) && countNear(19, c, 4) < 3) {
            if (q[2] + q[3] && veto()) return false;
            const bool alt = finishedCount(14) >= 2 && q[3] != 0 && count(13) < count(14);
            if (alt && requestTake(3, c)) return macro(3, c, 0), true;
            if (requestTake(2, c)) return macro(2, c, 0), true;
        }
        if (cell.coal >= 12 && rnd(100) > 75 && !jobNear(20, c, 3) && countNear(20, c, 5) < 4) {
            if (q[7] && veto()) return false;
            if (requestTake(7, c)) return macro(7, c, 0), true;
        }
        if (cell.stones >= 3 && !anyNear(2, c, 6) && !jobNear(2, c, 6)) {
            if (rnd(100) < 3) return macro(1, c, 0), true;
            if (q[1] && veto()) return false;
            if (requestTake(1, c)) return macro(1, c, 0), true;
        }
        if (cell.granite >= 12 && !jobNear(21, c, 5) && countNear(21, c, 5) < 2) {
            if (q[1] && veto()) return false;
            if (requestTake(1, c)) return macro(1, c, 1), true;
        }
        if (cell.fish >= 8 && !anyNear(3, c, 12) && !jobNear(3, c, 12)) {
            if (q[5] && veto()) return false;
            if (requestTake(5, c)) return macro(5, c, 2), true;
        }
        if (cell.stones >= P(158) && !anyNear(2, c, 8) && !jobNear(2, c, 8)) return order(2, c, 5), true;
        if (cell.trees >= P(156) && !anyNear(0, c, 6) && !jobNear(0, c, 8)) return order(0, c, 6), true;
        if (cell.fish >= P(160) && !anyNear(3, c, 10) && !jobNear(3, c, 10)) {
            order(3, c, 10);
            if (rnd16() & 1) requestDrop(5);
            return true;
        }
        if (cell.trees >= P(162) && !anyNear(4, c, 12) && !jobNear(4, c, 12)) return order(4, c, 8), true;
        if (cell.coal >= 12 && rnd(100) > 75 && !jobNear(20, c, 4) && countNear(20, c, 6) < 4 && requestTake(7, c)) return order(20, c, 6), true;
        if (cell.gold >= 12 && rnd(100) > 75 && !jobNear(18, c, 4) && countNear(18, c, 6) < 4 && requestTake(4, c)) return order(18, c, 6), true;
        if (cell.buildable >= 75 && cell.trees < 60 && cell.large >= 1 && rnd(1000) < 15 && stock(4) < 50 && !jobNear(6, c, 15) &&
            countNear(6, c, 15) < 3)
            return order(6, c, 6), true;
        return false;
    }
    void planEconomy() {
        for (int k = 0; k < 128; ++k)
            if (planEconomyCell()) return;
    }
    // Value of the enemy's buildings around a target.
    int targetValue(NodePos p) const {
        int v = 0;
        rings(p, 6, [&](NodePos q, int) {
            u16 id = buildingAt(q);
            if (id == kNo || g.friends(owner(q), me())) return true;
            int wt;
            switch (b(id).type) {
                case 12: wt = P(290); break;
                case 13: wt = P(288); break;
                case 14: wt = P(286); break;
                case 15: wt = P(280); break;
                case 18: wt = P(278); break;
                case 19: wt = P(282); break;
                case 20: wt = P(284); break;
                case 22: case 23: wt = P(292); break;
                case 24: wt = P(294); break;
                case 31: wt = P(276); break;
                default: wt = P(296); break;
            }
            v += b(id).finished ? wt : wt / 2;
            return true;
        });
        return v;
    }
    void attackWith(u16 target, int n, bool strong) {
        cmd::Attack a{me(), nodeOf(b(target)), n};
        a.strong = strong;
        g.attack(a);
    }
    void planAttacks() {
        auto& m = ai.attacks;
        if (++m.counterA >= P(260)) {
            m.counterA = 0;
            // Enemy military buildings in the border zone, round robin over
            // the military records.
            g.assignMilitaryRecords();
            std::vector<u16> record;  // military record -> building
            for (std::size_t i = 0; i < g.buildings_.size(); ++i) {
                const Building& x = g.buildings_[i];
                if (!x.used || x.militaryRecord == 0xFFFF) continue;
                if (x.militaryRecord >= record.size()) record.resize(x.militaryRecord + 1u, kNo);
                record[x.militaryRecord] = static_cast<u16>(i);
            }
            const int n = static_cast<int>(record.size());
            auto recordOwner = [](const Building& x) { return x.recordOwner == 0xFF ? x.player : x.recordOwner; };
            u16 best = kNo, first = kNo;
            int bestScore = 0, bestNeed = 0;
            for (int k = 0; k < P(262); ++k) {
                u16 r = kNo;
                const int start = m.iter == kNo || m.iter + 1 >= n ? 0 : m.iter + 1;
                for (int s = 0; s < n; ++s) {
                    const int i = (start + s) % n;
                    const u16 id = record[static_cast<std::size_t>(i)];
                    if (id != kNo && recordOwner(b(id)) != me()) {
                        r = static_cast<u16>(i);
                        break;
                    }
                }
                m.iter = r;
                if (r == kNo) break;
                if (first == kNo) first = r;
                else if (r == first) break;
                const u16 id = record[r];
                const Building& x = b(id);
                if (x.zone < P(264) || !x.occupied) continue;
                if (x.player == me() || g.friends(x.player, me())) continue;
                if (rnd(100) > P(270)) continue;
                const int avail = g.attackersAvailable(me(), nodeOf(x));
                if (avail < P(266)) continue;
                int inside = 0;
                for (int s : x.soldiers) inside += s;
                const int bonus = x.type == 25 ? P(298) : x.type == 26 ? P(300) : x.type == 27 ? P(302) : P(304);
                const int need = inside + static_cast<s16>(bonus);
                if (need > avail) continue;
                int score = targetValue(nodeOf(x)) + 10000;
                if (x.builtBy == me()) score += P(274);  // one it built itself
                if (score > bestScore) best = id, bestScore = score, bestNeed = need;
            }
            if (best != kNo) {
                const int avail = g.attackersAvailable(me(), nodeOf(b(best)));
                int count = std::min(avail, P(268));
                bestNeed = std::max(bestNeed, 1);
                if (count != bestNeed) count = bestNeed + rnd(100) * (count - bestNeed) / 100;
                attackWith(best, count, rnd(100) < P(272));
            }
        }
        if (++m.counterB >= P(306)) {
            m.counterB = 0;
            m.hqPlayer = (m.hqPlayer + 1) % 8;
            const int j = m.hqPlayer;
            if (j == me()) return;
            auto h = hq(j);
            if (!h) return;
            const u16 id = buildingAt(*h);
            if (id == kNo) return;
            const int avail = g.attackersAvailable(me(), *h);
            if (avail < P(308)) return;
            attackWith(id, std::min(avail, P(268)), rnd(100) < P(272));
        }
    }
    void manageStock() {
        auto& m = ai.stock;
        if (++m.counter < P(22)) return;
        m.counter = 0;
        for (int c = 0; c < 9; ++c) {
            auto k = static_cast<std::size_t>(c);
            if (m.timer[k]) --m.timer[k];
            if (m.cooldown[k]) --m.cooldown[k];
        }
        PlayerSettings& st = g.settings_[static_cast<std::size_t>(me())];
        if (!m.applied) {
            m.applied = true;
            for (int gr = 0; gr < kDistributionGroups; ++gr)
                for (int s = 0; s < 5; ++s) st.setDistribution(gr, s, P(40 + 10 * gr + 2 * s) & 0xFF);
            for (int i = 0; i < kToolTypes; ++i) st.tools[static_cast<std::size_t>(i)] = static_cast<u8>(P(100 + 2 * i) & 0xFF);
            for (int i = 0; i < kMilitarySettings; ++i) st.military[static_cast<std::size_t>(i)] = static_cast<u8>(P(188 + 2 * i) & 0xFF);
        }
        const auto home = hq(me());
        const NodePos H = home ? *home : NodePos{-1, -1};
        const NodePos any{-1, -1};
        const int L = land();
        const u16 s = nextWarehouse(m.warehouse);
        if (s != kNo) {
            m.warehouse = s;
            const Building& x = b(s);
            const NodePos p = nodeOf(x);
            auto ware = [&](int i) { return x.stock.wares[static_cast<std::size_t>(i)]; };
            if (L > 600 && ware(13) > P(24)) {
                if (!anyNear(15, p, 12) && !jobNear(15, p, 12)) order(15, p, 8);
                if (ware(11) < P(26) && countNear(20, p, 16) < 5 && !jobNear(20, p, 16)) order(20, p, 12);
            }
            if (L > 600 && ware(12) > P(28)) {
                if (countNear(12, p, 12) < 3 && !jobNear(12, p, 12)) order(12, p, 8);
                const int t = rnd(100) < P(30) ? 14 : 13;
                if (countNear(t, p, 12) < 2 && !jobNear(t, p, 12)) order(t, p, 8);
            }
            if (ware(0) > P(32) && countNear(5, p, 8) < 2 && !jobNear(5, p, 8)) order(5, p, 8);
            if (L > 600 && ware(5) > P(34) && countNear(11, p, 12) < 2 && !jobNear(11, p, 15)) {
                order(11, p, 15);
                if (!anyNear(30, p, 16) && !jobNear(30, p, 16)) order(30, p, 12);
            }
            if (L > 600 && ware(4) > P(36) && countNear(10, p, 12) < 2 && !jobNear(10, p, 15)) order(10, p, 15);
        }
        auto& q = m.queued;
        auto& t = m.timer;
        if (t[0] == 0 && q[0] == 0 && count(5) == 0) requestAdd(0, H, false);
        if (q[0] == 0 && count(5) < 2 && L > 300) requestAdd(0, any, false);
        if (q[0] == 0 && count(5) < 3 && L > 800) requestAdd(0, any, false);
        if (q[0] == 0 && count(5) < 5 && L > 1400) requestAdd(0, any, false);
        if (q[5] == 0 && L > 280 && L < 800) requestAdd(5, H, false);
        if (t[1] == 0 && q[1] == 0 && count(2) == 0) requestAdd(1, H, false);
        if (count(5) != 0) {
            if (t[0] == 0 && q[0] == 0 && count(5) <= L / P(124)) requestAdd(0, any, false);
            if (t[1] == 0 && q[1] == 0 && count(2) + count(21) <= L / P(126)) requestAdd(1, H, false);
            if (t[2] == 0 && q[2] == 0 && count(14) <= L / P(128)) requestAdd(2, any, false);
            if (t[4] == 0 && q[4] == 0 && count(15) <= L / P(130)) requestAdd(4, any, false);
            if (t[3] == 0 && q[3] == 0 && count(13) <= L / P(132)) requestAdd(3, any, false);
            if (t[8] == 0 && q[8] == 0 && count(8) < L / P(134)) requestAdd(8, any, false);
        }
    }
    void planDefence() {
        auto& m = ai.defence;
        if (++m.counter < P(318)) return;
        m.counter = 0;
        for (int k = 0; k < P(320) && map.w; ++k) {
            if (++m.cx == map.w) {
                m.cx = 0;
                if (++m.cy == map.h) m.cy = 0;
            }
            const NodePos c{8 * m.cx + 4, 8 * m.cy + 4};
            if (owner(c) != me()) continue;
            int A = 0, B = 0;
            rings(c, P(348), [&](NodePos p, int) {
                u16 id = buildingAt(p);
                if (id == kNo || owner(p) != me() || b(id).player != me() || !b(id).finished) return true;
                switch (b(id).type) {
                    case 13: A += P(330); break;
                    case 14: A += P(328); break;
                    case 15: A += P(322), B += P(338); break;
                    case 18: A += P(324); break;
                    case 22: case 23: A += P(326), B += P(340); break;
                    case 27: B += P(342); break;
                    case 28: B += P(344); break;
                    default: break;
                }
                return true;
            });
            if (B >= 100 && rnd(100) < P(346) && !anyNear(31, c, 12) && !jobNear(31, c, 15)) order(31, c, 12);
            if (A >= 100 && rnd(100) >= P(332)) {
                const int t = rnd(100) < P(334) ? 28 : 27;
                if (countNear(t, c, 10) < 3 && !jobNear(t, c, 12)) order(t, c, 12);
            }
        }
    }
    void applyMilitarySet(int set) {
        auto& mil = g.settings_[static_cast<std::size_t>(me())].military;
        for (int i = 0; i < 7; ++i) mil[static_cast<std::size_t>(i)] = static_cast<u8>(P(188 + 14 * set + 2 * i) & 0xFF);
    }
    int militaryWait() {
        auto dw = [&](int off) { return P(off) | P(off + 2) << 16; };
        return dw(350) + rnd(100) * (dw(354) - dw(350)) / 100;
    }
    void cycleMilitarySettings() {
        auto& m = ai.militaryCycle;
        if (m.mode == 0 && ++m.repick >= 120) {
            m.repick = 0;
            const int idx = rnd16() & 15;
            const int word = P(230 + (idx & ~1));
            m.set = (idx & 1 ? word >> 8 : word) & 0xFF;
            applyMilitarySet(m.set);
        }
        if (m.mode == 1) {
            if (--m.countdown <= 0) {
                applyMilitarySet(m.set);
                m.mode = 0;
                m.countdown = militaryWait();
            }
        } else if (--m.countdown <= 0) {
            auto& mil = g.settings_[static_cast<std::size_t>(me())].military;
            for (int i = 0; i < 7; ++i) mil[static_cast<std::size_t>(i)] = static_cast<u8>(P(246 + 2 * i) & 0xFF);
            m.mode = 1;
            m.countdown = 30;
        }
    }
    void adjustTools() {
        const int player = me();
        std::array<int, kToolTypes> shortage{};
        for (int i = 0; i < kToolTypes; ++i) {
            const int tool = kFirstTool + i;
            int wanted = 0, workers = 0;
            for (int job = 0; job < kJobTypes; ++job) {
                if (jobFigure(0, job).tool != tool) continue;
                for (int t = 0; t < kBuildingTypes; ++t) {
                    const BuildingTypeInfo& info = buildingType(t);
                    if (info.workerJob() != job || info.category() == 2 || info.category() == 3) continue;
                    wanted += count(t);
                }
                for (const Building& x : g.buildings_)
                    if (x.used && x.player == player) {
                        if (buildingType(x.type).category() == 2) workers += x.stock.people[static_cast<std::size_t>(job)];
                        else if (x.finished && buildingType(x.type).workerJob() == job && (x.workerHome || x.productivity > 0)) ++workers;
                    }
            }
            const int have = workers + stock(tool);
            if (wanted > have) shortage[static_cast<std::size_t>(i)] = wanted - have;
        }
        const int most = *std::max_element(shortage.begin(), shortage.end());
        if (most == 0) return;
        auto& tools = g.settings_[static_cast<std::size_t>(player & 7)].tools;
        for (int i = 0; i < kToolTypes; ++i) tools[static_cast<std::size_t>(i)] = static_cast<u8>(1000 * shortage[static_cast<std::size_t>(i)] / (10 * most));
    }
};

void classicMapInit(ClassicMap& m, const World& w) {
    m.w = w.width() >> 3, m.h = w.height() >> 3;
    m.cells.assign(static_cast<std::size_t>(m.w * m.h), {});
    m.cursor = 0;
    for (int i = 0; i < m.w * m.h; ++i) classicMapStep(m, w);
    m.cursor = 0;
}

// One cell: what its 64 nodes hold.
void classicMapStep(ClassicMap& m, const World& w) {
    if (m.cells.empty()) return;
    const int cx = m.cursor % m.w, cy = m.cursor / m.w;
    m.cursor = (m.cursor + 1) % static_cast<int>(m.cells.size());
    int stones = 0, trees = 0, iron = 0, coal = 0, gold = 0, granite = 0, fish = 0, large = 0, buildable = 0;
    for (int dy = 0; dy < 8; ++dy)
        for (int dx = 0; dx < 8; ++dx) {
            const NodePos p{8 * cx + dx, 8 * cy + dy};
            const u16 o = w.object(p);
            if ((o & 0xFC00) == 0xCC00) stones += o & 7;
            if ((o & 0xFC00) == 0xC400) ++trees;
            const u8 r = w.resources(p);
            if ((r & 0xE0) == 0x40) {
                const int amount = r & 7;
                switch (r & 0x18) {
                    case 0x00: coal += amount; break;
                    case 0x08: iron += amount; break;
                    case 0x10: gold += amount; break;
                    default: granite += amount; break;
                }
            }
            if ((r & 0xE0) == 0x80) fish += r & 7;
            if (qualityOf(w.quality(p)) == BuildQuality::Castle) ++large;
            if (terrainMaskAround(w, p) & terrain_mask::kAllBuildable) ++buildable;
        }
    auto cap = [](int v) { return static_cast<u8>(std::min(v, 250)); };
    ClassicMapCell& c = m.cells[static_cast<std::size_t>(cy * m.w + cx)];
    c.stones = cap(stones);
    c.trees = static_cast<u8>(trees * 100 / 64);
    c.iron = cap(iron / 2), c.coal = cap(coal / 2), c.gold = cap(gold / 2), c.granite = cap(granite / 2);
    c.fish = cap(fish);
    c.large = static_cast<u8>(large * 100 / 64);
    c.buildable = static_cast<u8>(buildable * 100 / 64);
}

void classicAiStart(Game& g, ClassicAi& ai, int player, int profile) {
    ai = ClassicAi{};
    ai.active = true;
    ai.player = player;
    ai.profile = profile & 3;
    ai.expansion.counter = 40 * player;
    ClassicAccess a(g, ai);
    ai.militaryCycle.countdown = a.militaryWait();
}

// Every 10 steps for this player: the periodic modules (every 40 steps),
// then all new jobs start, then one job of the round robin goes on.
void classicAiTick(Game& g, ClassicAi& ai, std::uint64_t step) {
    if (!ai.active) return;
    ClassicAccess a(g, ai);
    if (static_cast<int>(step & 7) == ai.player) {
        a.planExpansion();
        a.maintainRoads();
        a.planStorehouses();
        a.planEconomy();
        a.planAttacks();
        a.manageStock();
        a.planDefence();
        a.cycleMilitarySettings();
    }
    while (!ai.pending.empty()) {
        const u16 j = ai.pending.front();
        ai.pending.erase(ai.pending.begin());
        if (ai.jobs[j].used) a.start(j);
    }
    if (!ai.active_.empty()) {
        if (ai.rrCursor >= static_cast<int>(ai.active_.size())) ai.rrCursor = 0;
        const u16 j = ai.active_[static_cast<std::size_t>(ai.rrCursor++)];
        if (ai.jobs[j].used) a.continueJob(j);
    }
    const std::vector<u16> kill = ai.kill;
    ai.kill.clear();
    for (u16 j : kill) a.remove(j);
}

// For each tool: the buildings (finished or not, but no storehouses or
// military buildings) whose worker needs it, less the workers there are and
// the tools in stock. The weights become the shortages scaled so the
// largest is 100; with no shortage at all they stay as they are.
void classicAdjustTools(Game& g, int player) {
    ClassicAi view;
    view.player = player;
    ClassicAccess(g, view).adjustTools();
}

}  // namespace s2
