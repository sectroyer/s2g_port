// Workers and production. See docs/rules/production.md.
#include "sim/game.h"

#include "sim/build_quality.h"

#include <algorithm>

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
std::vector<NodePos> spiralSearch(const World& w, NodePos centre, int radius, int maxCount, Pred pred) {
    std::vector<NodePos> found;
    NodePos p = centre;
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

std::optional<std::vector<Dir>> Game::offRoadPath(NodePos from, NodePos to, int maxSteps) const {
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
            if (!(q == to) && !nodePassable(world_, q)) continue;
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

// Finished buildings with a worker job get one from the storehouse.
void Game::requestWorkers() {
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        Building& b = buildings_[i];
        if (!b.used || !b.finished || b.workerRequested || b.workerHome || b.type == kBuildingHeadquarters) continue;
        const BuildingTypeInfo& info = buildingType(b.type);
        int job = info.workerJob();
        if (info.category() != 1 || job == 0xFF || job >= kJobTypes) continue;
        Building* store = storehouseOf(b.player);
        if (!store || store->stock.people[static_cast<std::size_t>(job)] <= 0) continue;
        const Flag* from = network_.flag(store->flag);
        const Flag* to = network_.flag(b.flag);
        if (!from || !to) continue;
        auto path = figures_.pathBetweenFlags(from->pos, to->pos);
        if (!path) continue;
        path->push_back(Dir::NorthWest);
        u16 id = figures_.spawn(b.player, static_cast<FigureJob>(job), FigureState::GoingToWork, from->pos, *path);
        figures_.at(id).building = static_cast<u16>(i);
        --store->stock.people[static_cast<std::size_t>(job)];
        b.workerRequested = true;
    }
}

// Storehouses send workshops their input wares, up to what each stores.
void Game::supplyInputs() {
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        Building& b = buildings_[i];
        if (!b.used || !b.finished || b.type == kBuildingHeadquarters) continue;
        const BuildingTypeInfo& info = buildingType(b.type);
        if (info.category() != 1) continue;
        Building* store = storehouseOf(b.player);
        if (!store) continue;
        for (std::size_t k = 0; k < 4; ++k) {
            int ware = info.input(static_cast<int>(k));
            if (ware == 0xFF || ware >= kWareTypes) continue;
            if (b.inputs[k] + b.inputsOrdered[k] >= info.inputCapacity(static_cast<int>(k))) continue;
            if (store->stock.wares[static_cast<std::size_t>(ware)] <= 0) continue;
            if (!newWare(b.player, ware, store->flag, static_cast<u16>(i))) continue;
            ++b.inputsOrdered[k];
            --store->stock.wares[static_cast<std::size_t>(ware)];
            break;  // one ware per building and round
        }
    }
}

// The first product in the output slots goes onto the flag, to the storehouse.
bool Game::putOutProduct(Building& b) {
    u16 store = storehouseIndexOf(b.player);
    for (u8& slot : b.outputs) {
        if (slot == 0xFF) continue;
        if (store == kNone || !newWare(b.player, slot, b.flag, store)) return true;  // try again next round
        slot = 0xFF;
        return true;
    }
    return false;  // nothing left
}

// End of a work cycle (the game's rule): workers who work outside bring their
// product themselves; workshops put theirs into a free output slot.
void Game::endCycle(Building& b) {
    int product;
    switch (b.type) {
        case 0: case 1: case 2: case 3: case 4: case 6: return;
        case 13: {  // metalworks: a tool, picked at random (by the tool settings: all equal for now)
            product = 16 + static_cast<int>(rng_.below(12));
            break;
        }
        case 14:  // armory: shield and sword in turn
            product = b.alternate ? 28 : 29;
            b.alternate = !b.alternate;
            break;
        case 16: product = 30; break;  // shipyard: boats
        default: product = buildingType(b.type).product(); break;
    }
    if (product == 0xFF) return;
    const int slots = std::min(4, buildingType(b.type).outputSlots());
    for (int i = 0; i < slots; ++i)
        if (b.outputs[static_cast<std::size_t>(i)] == 0xFF) {
            b.outputs[static_cast<std::size_t>(i)] = static_cast<u8>(product);
            return;
        }
}

// Every 48 steps, like the game: put a product out, count the wait between
// cycles, or look for work.
void Game::productionRound() {
    for (std::size_t i = 0; i < buildings_.size(); ++i) {
        Building& b = buildings_[i];
        if (!b.used || !b.finished || buildingType(b.type).category() != 1) continue;
        if (b.output > 0) {
            // Products a worker brought home go into the output slots.
            for (u8& slot : b.outputs)
                if (slot == 0xFF && b.output > 0) slot = static_cast<u8>(buildingType(b.type).product()), --b.output;
        }
        bool hasOutput = std::any_of(b.outputs.begin(), b.outputs.end(), [](u8 v) { return v != 0xFF; });
        if (hasOutput && b.workerHome) {
            putOutProduct(b);
        } else if (b.waiting) {
            if (++b.waitCount >= buildingType(b.type).cycleWait()) {
                if (b.workerHome) {
                    b.waiting = false, b.waitCount = 0;
                    endCycle(b);
                } else {
                    --b.waitCount;
                }
            }
        } else if (b.workerHome) {
            startWork(static_cast<u16>(i));
        }
    }
}

bool Game::startWork(u16 buildingId) {
    Building& b = buildings_[buildingId];
    const NodePos home{b.pos[0], b.pos[1]};
    std::vector<NodePos> places;
    switch (b.type) {
        case 0:  // woodcutter: grown trees, radius 6, up to 5 candidates
            places = spiralSearch(world_, home, 6, 5, [&](NodePos p) {
                u16 o = world_.object(p);
                return (o & kTreeTypeMask) == kTreeType && treeStage(o) == 3 && !(o & kTreeFalling) && fellable(treeSpecies(o));
            });
            break;
        case 1:  // forester: free plain land, radius 6, up to 8 candidates
            places = spiralSearch(world_, home, 6, 8, [&](NodePos p) {
                return (world_.quality(p) & 0x08) == 0 && world_.object(p) == 0 && world_.roads(p) == 0 && world_.owner(p) == b.player;
            });
            break;
        case 2: case 3: case 4: case 6:  // quarry, fisher, hunter, farm: not yet
        case 18: case 19: case 20: case 21:  // mines: need food and resources, not yet
        case 31:  // catapult
            return false;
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
            return true;
        }
    }
    if (places.empty()) return false;
    NodePos target = places[rng_.below(static_cast<std::uint32_t>(places.size()))];
    const Flag* flag = network_.flag(b.flag);
    if (!flag) return false;
    auto path = offRoadPath(flag->pos, target, 60);
    if (!path) return false;
    std::vector<Dir> steps{Dir::SouthEast};  // out of the building to its flag
    steps.insert(steps.end(), path->begin(), path->end());
    u16 id = figures_.spawn(b.player, static_cast<FigureJob>(buildingType(b.type).workerJob()), FigureState::GoingOut, home, steps);
    Figure& f = figures_.at(id);
    f.building = buildingId;
    f.workPos = target;
    b.workerHome = false;
    b.waiting = true;
    b.waitCount = 0;
    return true;
}

void Game::workerReady(u16 id, Figure& f) {
    (void)id;
    if (f.building >= buildings_.size() || !buildings_[f.building].used) {
        f = Figure{};
        return;
    }
    Building& b = buildings_[f.building];
    switch (f.state) {
        case FigureState::GoingToWork:
            b.workerHome = true;
            f = Figure{};
            return;
        case FigureState::GoingOut: {
            // Something else may have happened to the spot meanwhile.
            u16 o = world_.object(f.workPos);
            bool ok = f.job == FigureJob::Woodcutter
                          ? (o & kTreeTypeMask) == kTreeType && treeStage(o) == 3 && !(o & kTreeFalling)
                          : o == 0;
            f.state = FigureState::Working;
            f.workTimer = ok ? (f.job == FigureJob::Woodcutter ? kFellSteps + 4 * kFallStageSteps : kPlantSteps) : 0;
            f.task = ok ? 1 : 0;
            return;
        }
        case FigureState::Working: {
            if (f.workTimer > 0) {
                --f.workTimer;
                if (f.job == FigureJob::Woodcutter && f.task == 1 && f.workTimer < 4 * kFallStageSteps) {
                    // The tree falls: stages 0..3 of its falling sprites.
                    u16 o = world_.object(f.workPos);
                    int stage = 3 - f.workTimer / kFallStageSteps;
                    world_.setObject(f.workPos, static_cast<u16>((o & 0xFFC0) | kTreeFalling | stage << 4));
                }
                return;
            }
            if (f.task == 1) {
                if (f.job == FigureJob::Woodcutter) {
                    world_.setObject(f.workPos, 0);
                    f.carryItem = static_cast<u8>(wareGraphic(buildingType(b.type).product()));
                } else {
                    int species = kPlantedSpecies[rng_.below(std::size(kPlantedSpecies))];
                    world_.setObject(f.workPos, treeObject(species, 0));
                }
                updateBuildQualityNeighbourhood(world_, f.workPos);
            }
            // Back home: off-road to the flag, then into the building.
            const Flag* flag = network_.flag(b.flag);
            auto path = flag ? offRoadPath(f.pos, flag->pos, 60) : std::nullopt;
            std::vector<Dir> steps = path ? *path : std::vector<Dir>{};
            steps.push_back(Dir::NorthWest);
            f.state = FigureState::Returning;
            figures_.go(f, steps);
            return;
        }
        case FigureState::Returning:
            if (f.job == FigureJob::Woodcutter && f.task == 1) ++b.output;
            b.workerHome = true;
            f = Figure{};
            return;
        default: return;
    }
}

}  // namespace s2
