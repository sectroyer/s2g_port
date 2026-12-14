// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sim/building_types.h"
#include "sim/classic_ai.h"
#include "sim/figures.h"
#include "sim/network.h"
#include "sim/settings.h"
#include "sim/ships.h"
#include "sim/statistics.h"
#include "sim/wares.h"
#include "formats/anim.h"
#include "formats/rtx.h"
#include "sim/mission.h"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <utility>
#include <stdexcept>
#include <unordered_set>
#include <variant>

namespace s2 {

// Deterministic pseudo-random generator for the simulation (never seeded from
// the clock; the seed is part of the game state).
class Rng {
public:
    explicit Rng(std::uint32_t seed = 1) : state_(seed ? seed : 1) {}
    std::uint32_t next() {
        // xorshift32
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return state_;
    }
    // Uniform in [0, n).
    std::uint32_t below(std::uint32_t n) { return n ? next() % n : 0; }
    std::uint32_t state() const { return state_; }
    template <typename A>
    void serialize(A& a) {
        io(a, state_);
    }

private:
    std::uint32_t state_;
};

// Player commands. Everything a player can do goes through these, so a game is
// fully described by its initial state, the seed and the command list.
namespace cmd {
struct PlaceFlag {
    int player;
    NodePos pos;
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, pos);
    }
};
struct BuildRoad {
    int player;
    NodePos from;  // a flag of the player
    NodePos to;    // target node (a flag is placed there if needed)
    RoadType type = RoadType::Normal;
    // If given, the road follows these steps from `from` (as laid out with a
    // RoadPlan); `to` is then ignored.
    std::vector<Dir> steps = {};
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, from), io(a, to), io(a, type), io(a, steps);
    }
};
struct PlaceBuilding {
    int player;
    NodePos pos;
    int type;
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, pos), io(a, type);
    }
};
struct DestroyBuilding {
    int player;
    NodePos pos;  // the building's node
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, pos);
    }
};
struct RemoveFlag {
    int player;
    NodePos pos;
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, pos);
    }
};
struct SendGeologist {
    int player;
    NodePos flag;  // one of the player's flags
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, flag);
    }
};
struct SendScout {
    int player;
    NodePos flag;  // one of the player's flags
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, flag);
    }
};
struct Attack {
    int player;
    NodePos target;      // the enemy building's node
    int soldiers;        // how many to send at most
    bool strong = true;  // the strongest soldiers first, else the weakest
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, target), io(a, soldiers), io(a, strong);
    }
};
struct RemoveRoad {
    int player;
    NodePos node;  // any node of the road (not a flag)
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, node);
    }
};
// Economy settings (see PlayerSettings).
struct SetDistribution {
    int player;
    int group, slot, value;
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, group), io(a, slot), io(a, value);
    }
};
struct SetTransportRank {
    int player;
    int group, rank;
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, group), io(a, rank);
    }
};
struct SetTool {
    int player;
    int tool, value;  // tool 0..11 (wares 16..27), weight 0..100
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, tool), io(a, value);
    }
};
struct SetMilitary {
    int player;
    int setting, value;  // a MilitarySetting, 0..100
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, setting), io(a, value);
    }
};
// Ships: a shipyard builds ships or boats; a harbour prepares an
// expedition; an expedition ship is steered.
struct SetShipyardMode {
    int player;
    NodePos pos;  // the shipyard's node
    bool ships;
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, pos), io(a, ships);
    }
};
// Production on or off (a military building: coins on or off).
struct SetProduction {
    int player;
    NodePos pos;  // the building's node
    bool stopped;
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, pos), io(a, stopped);
    }
};
// A storehouse's setting for a ware or a job (Building::kStoreNot / kStoreOut bits).
struct SetStorehouse {
    int player;
    NodePos pos;  // the storehouse's node
    bool people;
    int index;
    u8 flags;
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, pos), io(a, people), io(a, index), io(a, flags);
    }
};
// The headquarters' reserve: one more (+1) or one less (-1) soldier of a rank.
struct SetReserve {
    int player;
    NodePos pos;  // the headquarters' node
    int rank;
    int change;
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, pos), io(a, rank), io(a, change);
    }
};
struct PrepareExpedition {
    int player;
    NodePos pos;  // the harbour's node
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, pos);
    }
};
struct ShipCommand {
    static constexpr int kFound = 6, kCancel = 7;
    int player;
    int ship;
    int action;  // 0..5 sail that way, kFound a colony, kCancel the expedition
    template <typename A>
    void serialize(A& a) {
        io(a, player), io(a, ship), io(a, action);
    }
};
}  // namespace cmd

using Command = std::variant<cmd::PlaceFlag, cmd::BuildRoad, cmd::PlaceBuilding, cmd::RemoveRoad, cmd::Attack,
                             cmd::DestroyBuilding, cmd::RemoveFlag, cmd::SendGeologist, cmd::SetDistribution, cmd::SetTransportRank,
                             cmd::SetTool, cmd::SetMilitary, cmd::SetShipyardMode, cmd::PrepareExpedition, cmd::ShipCommand, cmd::SetProduction, cmd::SetStorehouse, cmd::SendScout, cmd::SetReserve>;

struct ScheduledCommand {
    std::uint64_t tick;
    Command command;
    template <typename A>
    void serialize(A& a) {
        io(a, tick);
        u8 kind = static_cast<u8>(command.index());
        io(a, kind);
        if constexpr (A::kReading) {
            switch (kind) {
                case 0: command = cmd::PlaceFlag{}; break;
                case 1: command = cmd::BuildRoad{}; break;
                case 2: command = cmd::PlaceBuilding{}; break;
                case 3: command = cmd::RemoveRoad{}; break;
                case 4: command = cmd::Attack{}; break;
                case 5: command = cmd::DestroyBuilding{}; break;
                case 6: command = cmd::RemoveFlag{}; break;
                case 7: command = cmd::SendGeologist{}; break;
                case 8: command = cmd::SetDistribution{}; break;
                case 9: command = cmd::SetTransportRank{}; break;
                case 10: command = cmd::SetTool{}; break;
                case 11: command = cmd::SetMilitary{}; break;
                case 12: command = cmd::SetShipyardMode{}; break;
                case 13: command = cmd::PrepareExpedition{}; break;
                case 14: command = cmd::ShipCommand{}; break;
                case 15: command = cmd::SetProduction{}; break;
                case 16: command = cmd::SetStorehouse{}; break;
                case 17: command = cmd::SendScout{}; break;
                case 18: command = cmd::SetReserve{}; break;
                default: throw std::runtime_error("save game: bad command");
            }
        }
        std::visit([&](auto& c) { c.serialize(a); }, command);
    }
};

// Converts wall-clock time into simulation steps exactly like the original:
// a 60 Hz clock; each frame steps = (clock - last) * 8 / 60, at most 8, and
// `last` only moves when at least one step is taken (the remainder is dropped).
// That is about 8 steps per second. (The game's speed setting runs each step
// several times; above 5 times it takes one step a frame: see timing.md.)
class StepClock {
public:
    static constexpr int kClockHz = 60;
    static constexpr int kStepsPerClockSecond = 8;
    static constexpr int kMaxStepsPerFrame = 8;

    // `clockTicks`: the 60 Hz clock now. Returns steps to run this frame.
    int stepsFor(std::uint64_t clockTicks) {
        if (!started_) {
            started_ = true;
            last_ = clockTicks;
            return 1;
        }
        std::uint64_t steps = (clockTicks - last_) * kStepsPerClockSecond / kClockHz;
        if (steps == 0) return 0;
        last_ = clockTicks;
        return static_cast<int>(std::min<std::uint64_t>(steps, kMaxStepsPerFrame));
    }

private:
    bool started_ = false;
    std::uint64_t last_ = 0;
};

// The simulation: world, road network, tick counter, RNG and pending commands.
// Advances only through tick(); StepClock decides how many ticks a frame runs.
class Game {
public:

    // `startGoods`: the headquarters' stock factor (unlimited play: small 1, normal 2, large 4).
    Game(const MapFile& map, std::uint32_t seed, int startGoods = kStartGoodsFactor);
    // A game saved by the original game, carried on (see game_original.cpp).
    Game(const OriginalSave& save, std::uint32_t seed);
    // The road network and the figures refer to this game's world: no copies.
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    // Queues a command for the next tick (or a later one).
    void submit(Command c, std::uint64_t atTick = 0);
    void tick();

    std::uint64_t currentTick() const { return tick_; }
    const World& world() const { return world_; }
    const RoadNetwork& network() const { return network_; }
    // Direct access for tests and the demo (bypasses the command queue).
    RoadNetwork& networkForTesting() { return network_; }
    World& worldForTesting() { return world_; }
    Building& buildingForTesting(u16 id) { return buildings_[id]; }
    // A building placed directly (its land claimed), and a ship launched at a node.
    std::optional<u16> addBuildingForTesting(int player, NodePos pos, int type, bool finished) {
        auto id = addBuilding(player, pos, type, finished);
        if (id) updateTerritory();
        return id;
    }
    void addShipForTesting(int player, NodePos at) { createShip(player, at); }
    Ship& shipForTesting(std::size_t i) { return ships_[i]; }
    const Figures& figures() const { return figures_; }
    const std::vector<World::StartPos>& headquarters() const { return headquarters_; }
    const std::vector<Building>& buildings() const { return buildings_; }
    const std::vector<Ware>& wares() const { return wares_; }
    Rng& rng() { return rng_; }

    // The game's work animations (ROM_ANIM.DAT). Without them work takes
    // fixed times; with them it lasts as long as the animation.
    void setAnimations(const Animations* a) { animations_ = a; }
    const Animations* animations() const { return animations_; }

    // Missions: set the game up from a mission script and watch its events
    // (every 20 steps, like the game). Messages are queued for the UI.
    void startMission(const std::vector<RtxCommand>& script);
    // A game saved by the original during a mission: if `script` is that
    // mission's (its events still to come are all in it), the mission goes on
    // from where the save is (the events that happened are done). False if
    // not.
    bool continueMission(const std::vector<RtxCommand>& script, const OriginalSave& save);
    const MissionState& mission() const { return mission_; }
    // (For tests) the open requests: building, job (0xFF a ware), priority.
    std::vector<std::array<int, 3>> requestList() const {
        std::vector<std::array<int, 3>> v;
        for (const auto& r : requests_)
            if (r.used) v.push_back({r.building, r.job, r.priority});
        return v;
    }
    std::vector<MissionMessage> takeMissionMessages() { return std::exchange(missionMessages_, {}); }
    bool missionMessagePending() const { return !missionMessages_.empty(); }
    // Computer players a mission asks for (player numbers).
    const std::vector<int>& missionComputers() const { return missionComputers_; }
    // The leader (character 0..11) a mission gives a computer player, or -1.
    int missionLeader(int player) const { return missionLeaders_[static_cast<std::size_t>(player & 7)]; }
    // What a player's geologists have found: iron, gold, coal, granite, water.
    bool found(int player, int kind) const { return found_[static_cast<std::size_t>(player & 7)][static_cast<std::size_t>(kind % 5)]; }
    // Whether `player` may build `type` (missions allow buildings step by step).
    bool buildingAllowed(int player, int type) const { return allowed_[static_cast<std::size_t>(player & 7)][static_cast<std::size_t>(type & 31)]; }

    // A player's statistics (sampled like the game, see statistics.h).
    const PlayerStatistics& statistics(int player) const { return stats_[static_cast<std::size_t>(player & 7)]; }
    // The values of a sample taken now.
    StatSample currentSample(int player) const;
    // The productivity of a building type, the game's way (-1: none of them);
    // see docs/rules/statistics.md.
    // A building type's productivity for the player as the game last worked
    // it out (every 400 steps; -1 a type without one).
    int typeProductivity(int player, int type) const;
    // The game's step counter during this step (0..11519, see tick()).
    std::uint64_t cycle() const { return (tick_ + 2) % 11520; }

    // How many soldiers an attack by `player` on the building at `target`
    // could take now (what the attack window shows).
    int attackersAvailable(int player, NodePos target) const;

    // Unlimited play's objective, checked every 100 steps: a player who
    // reaches it wins; player 0 loses when it has no building left.
    // Headquarters: the world campaign's, the last player with a headquarters wins.
    enum class Objective : u8 { None, ThreeQuarters, Domination, Headquarters };
    // Alliances: players with the same team number (not 0) do not fight each
    // other (the world campaign allies the computer players).
    void setTeam(int player, int team) { team_[static_cast<std::size_t>(player & 7)] = static_cast<u8>(team); }
    bool friends(int a, int b) const {
        return a == b || (team_[static_cast<std::size_t>(a & 7)] != 0 && team_[static_cast<std::size_t>(a & 7)] == team_[static_cast<std::size_t>(b & 7)]) ||
               allied_[static_cast<std::size_t>(8 * (a & 7) + (b & 7))] || allied_[static_cast<std::size_t>(8 * (b & 7) + (a & 7))];
    }
    // A mission's alliance: computer player `a` takes `b` as a friend
    // (GLOBAL_SET_COMPUTER_ALLIANCE; friends() counts it both ways).
    void setAlliance(int a, int b) { allied_[static_cast<std::size_t>(8 * (a & 7) + (b & 7))] = 1; }
    // A mission's barriers: no computer player builds a military building
    // nearer than `radius` to (x, y) (GLOBAL_SET_COMPUTER_BARRIER, up to 10).
    struct Barrier {
        int radius = 0, x = 0, y = 0;
        template <typename A>
        void serialize(A& a) {
            io(a, radius), io(a, x), io(a, y);
        }
    };
    // (The game's distance here: the square root of dx² + dy², rounded down,
    // on the plain coordinates.)
    bool inBarrier(NodePos p) const {
        for (const Barrier& b : barriers_) {
            const std::int64_t dx = p.x - b.x, dy = p.y - b.y, n = dx * dx + dy * dy;
            std::int64_t r = 0;
            while ((r + 1) * (r + 1) <= n) ++r;
            if (r < b.radius) return true;
        }
        return false;
    }
    void setObjective(Objective o) { objective_ = o; }
    Objective objective() const { return objective_; }
    // The winner (or -1), and whether the game is over.
    int winner() const { return winner_; }
    bool over() const { return over_; }

    // The game's own computer player for `player` (difficulty 0..3), from now on.
    void startClassicAi(int player, int profile);
    // Finished military buildings without a military record get the lowest
    // free ones (in building order).
    void assignMilitaryRecords();
    bool classicAi(int player) const { return classicAi_[static_cast<std::size_t>(player & 7)].active; }
    // A person takes the player over (a saved game continued over the network): its computer player stops.
    void stopClassicAi(int player) { classicAi_[static_cast<std::size_t>(player & 7)].active = false; }

    // A player's economy settings (distribution, transport order, tools).
    const PlayerSettings& settings(int player) const { return settings_[static_cast<std::size_t>(player & 7)]; }

    // Sounds started since the last call (sound id, where).
    struct SoundEvent {
        int sound;
        NodePos pos;
    };
    // The game's messages (letters) to a player, with the game's kind numbers
    // (see docs/rules/messages.md): where it happened, a building type to
    // show (or -1), and for a geologist the resource (0..4), for ships the ship.
    struct Notice {
        enum Kind : u8 {
            MilitaryOccupied = 0, GeologistFound = 1, NotSaved30 = 4, NotSaved60 = 5, NewBuildingType = 7, EmergencyOn = 8, EmergencyOff = 9, StorehouseReady = 10, MineExhausted = 11,
            WellDry = 12, NoShipSite = 13, ShipBuilt = 14, BuildingLost = 15, BuildingTaken = 16, NoFish = 17,
            NoStones = 18, ExpeditionReady = 19, ExpeditionLanded = 20, LookoutOccupied = 21, LandLost = 22, Bombarded = 23, UnderAttack = 24
        };
        int player;
        Kind kind;
        int ship;  // the ship, the geologist's resource, or -1
        NodePos pos;
        int buildingType = -1;
    };
    std::vector<Notice> takeNotices() { return std::exchange(notices_, {}); }
    std::vector<SoundEvent> takeSoundEvents() { return std::exchange(soundEvents_, {}); }

    // Saving and loading: the whole state in the port's own format (see
    // docs/formats/savegame.md). load() replaces this game's state.
    Bytes save() const;
    void load(ByteSpan data);
    static constexpr u32 kSaveMagic = 0x53325053;  // "SP2S" little-endian
    static constexpr u32 kSaveVersion = 31;
    static constexpr u32 kOldestSaveVersion = 10;  // older saves still load

    // Hash of the complete simulation state (for replays/lockstep checks).
    std::uint64_t stateHash() const;

    static constexpr int kStartGoodsFactor = 2;  // normal start-goods setting

    // Soldiers are sent from buildings within this many nodes of the target.
    static constexpr int kAttackRange = 47;

    // True if `type` may be placed at `pos` (building quality vs. its size;
    // harbours only on harbour sites).
    bool buildingFits(NodePos pos, int type) const;

    // Ships and harbours (game_ships.cpp, docs/rules/ships.md).
    const std::vector<Ship>& ships() const { return ships_; }
    const std::vector<Harbour>& harbours() const { return harbours_; }
    // The sea a node belongs to (0xFF: not a sea node).
    u8 seaAt(NodePos p) const;
    // The land region (island) of a node, 0xFF for none (as the game keeps
    // them; derived from the terrain).
    u8 landAt(NodePos p) const;
    // A harbour may be built here (map mark).
    bool harbourSite(NodePos p) const;
    // An expedition ship's options: a harbour site lies that way (0..5).
    std::array<bool, 6> expeditionWays(const Ship& s) const;
    // The ways' targets as the game's search finds them from where the ship lies.
    std::array<std::optional<NodePos>, 6> expeditionSites(const Ship& s) const;
    bool expeditionCanFound(const Ship& s) const;

    // Job requests (builders, workers, donkeys) are handled every 16 steps.
    static constexpr int kDispatchPeriod = 16;
    // Requests are served from storehouses within this road cost (the game's 250).
    static constexpr int kRequestReach = 250;
    // Production buildings decide every 48 steps (the game's period).
    static constexpr int kProductionPeriod = 48;
    // Outside work durations, in steps (see docs/rules/production.md).
    static constexpr int kFellSteps = 64;
    static constexpr int kFallStageSteps = 6;
    static constexpr int kPlantSteps = 48;
    // The hunter without the animations: the shot 15 steps, the butchering 55
    // (the lengths of the game's records).
    static constexpr int kShotSteps = 15, kButcherSteps = 55;

private:
    template <typename A>
    void serialize(A& a) {
        io(a, world_), io(a, network_), io(a, figures_), io(a, rng_), io(a, tick_), io(a, pending_), io(a, headquarters_);
        io(a, buildings_), io(a, wares_), io(a, requests_), io(a, nations_);
        io(a, growthRow_), io(a, growthCall_), io(a, fieldRow_), io(a, fieldCount_), io(a, fieldPhase_), io(a, spawnX_), io(a, spawnY_), io(a, burnRow_);
        io(a, mission_), io(a, missionComputers_), io(a, missionLeaders_), io(a, allowed_), io(a, found_), io(a, settings_), io(a, stats_), io(a, objective_), io(a, winner_), io(a, over_), io(a, classicMap_), io(a, classicAi_);
        if (a.version >= 11) io(a, harbours_), io(a, ships_), io(a, shipsBuilt_), io(a, personRequests_);
        if (a.version >= 14) io(a, emergency_);
        if (a.version >= 15) io(a, shots_);
        if (a.version >= 16) io(a, team_);
        if (a.version >= 19) io(a, claimCounter_);
        if (a.version >= 21) io(a, allied_), io(a, barriers_);
        if (a.version >= 31) io(a, typeProductivity_);
    }
    void execute(const Command& c);
    std::optional<u16> addBuilding(int player, NodePos pos, int type, bool finished);

    // Economy (game_economy.cpp).
    void dispatch();
    void figureReady(u16 id);
    void carrierReady(u16 id, Figure& f);
    void builderReady(u16 id, Figure& f);
    void builderStep(Figure& f, Building& site);
    void buildersStep();
    void carrierStepToward(Figure& f, const Road& r);
    bool carrierTakeWaiting(u16 id, Figure& f, const Road& r, int end);
    // The slot of a ware at `fl` waiting to go along `road` (the first in
    // transport order), or -1.
    int returnWareSlot(const Flag& fl, u16 road) const;
    void carrierAfterDrop(u16 id, Figure& f, const Road& r);
    void deliver(u16 ware);
    std::optional<u16> newWare(int player, int type, u16 flag, u16 destination);
    void carrierOutReady(Figure& f);
    int freeSlot(const Flag& f) const;
    // Storehouses (headquarters, storehouses, harbours: category 2, finished).
    bool isStorehouse(const Building& b) const;
    // The storehouse of `player` that is cheapest to reach by road from flag
    // `nearFlag` and passes `accept`; kNone if there is none.
    u16 nearestStorehouse(int player, u16 nearFlag, const std::function<bool(const Building&)>& accept = {}, int maxCost = 1 << 30) const;
    Building* storehouseOf(int player);
    // Where a settler of `job` goes home: the cheapest storehouse that takes it in.
    u16 homeFor(int player, u16 nearFlag, int job, int maxCost = 1 << 30) const;
    // A settler going home from flag `fromFlag` (standing on it): along the
    // roads to the nearest storehouse within the game's 250 that takes his
    // job; with none in reach he is lost (see docs/rules/figures.md).
    void sendHome(Figure& f, u16 fromFlag);
    void becomeLost(Figure& f);
    // A road (or a flag's roads) about to go: the settlers walking along it are
    // lost, as in the game.
    void loseWalkersOn(u16 road);
    void loseWalkersAtFlag(u16 flag);
    void lostStep(Figure& f);
    std::uint64_t lostSearchTick_ = ~std::uint64_t{0};  // one lost settler looks for a storehouse per step
    struct LostSpawn {
        int player, job;
        NodePos pos;
    };
    std::vector<LostSpawn> lostSpawns_;  // made at the end of the step
    // Every other production round a storehouse sends out one ware set to go
    // out, in transport order; in the rounds between, one such settler.
    void takeOut(u16 storehouse);
    u16 storehouseIndexOf(int player) const;

    // Production (game_production.cpp).
    void productionRound();
    void growTrees();
    bool startWork(u16 buildingId);
    void workerReady(u16 id, Figure& f);
    // The hunter's work, step by step (see docs/rules/animals.md).
    void hunterReady(u16 id, Figure& f, Building& b);
    void hunterGoHome(Figure& f, Building& b, bool withMeat);
    // An animal with a hunter waiting near it: he shoots.
    void hunterShoots(u16 hunter, const Figure& animal);
    void requestWorkers();
    void requestInputs();
    void constructionRound(Building& b);
    void serveRequests();
    // The emergency programme (the game's rule): with no woodcutter or no
    // sawmill and too few boards (stones) left to build the missing ones,
    // boards and stones go only to one woodcutter's and one sawmill's site.
    struct Emergency {
        bool on = false;
        u16 woodcutter = kNone, sawmill = kNone;  // the sites chosen
        template <typename A>
        void serialize(A& a) {
            io(a, on), io(a, woodcutter), io(a, sawmill);
        }
    };
    std::array<Emergency, 8> emergency_{};
    // Whether the programme keeps `ware` from building `bi` (the store holds `stock`).
    bool emergencyHolds(u16 bi, int ware, int stock);
public:
    bool emergency(int player) const { return emergency_[static_cast<std::size_t>(player & 7)].on; }
private:
    int wareWant(u16 building, int ware) const;
    void assignDestinations();
    struct WareRequest {
        u16 building;
        u8 ware;
        u8 priority = 0;  // 0..100: grows while waiting, served highest first
        // Overseas: the harbour (record) this request's island waits at, and
        // for a harbour's own request the harbour (record) it was made for.
        u16 harbour = kNone;
        u16 origin = kNone;
        // A person sent for (the game keeps them in the same table): the job
        // (0xFF: a ware request).
        u8 job = 0xFF;
        u16 road = kNone;  // a helper or donkey for a road (building unused)
        bool used = true;  // a free slot is taken by the next request (the game's lowest free)
        bool person() const { return job != 0xFF; }
        template <typename A>
        void serialize(A& a) {
            io(a, building), io(a, ware), io(a, priority);
            if (a.version >= 11) io(a, harbour), io(a, origin);
            if (a.version >= 28) io(a, job);
            if (a.version >= 29) io(a, road);
            if (a.version >= 30) io(a, used);
        }
    };
    // A person sent for: to a harbour (overseas, or an expedition's builder).
    struct PersonRequest {
        u16 building;
        u8 job;
        u16 origin = kNone;  // the harbour record it was made for (overseas)
        template <typename A>
        void serialize(A& a) {
            io(a, building), io(a, job), io(a, origin);
        }
    };
    std::vector<PersonRequest> personRequests_;
    void servePersonRequests();
    // A new request, with the priority the player's settings give it.
    void addRequest(u16 building, int ware);
    // Puts a request into the lowest free slot of the table.
    void putRequest(const WareRequest& r);
    // A request for a worker of `job` for a building (the game's: priority 50).
    // `slot`: a loaded request goes back to its slot of the saved table (the
    // order the game serves equals in).
    void addPersonRequest(u16 building, int job, int priority = 50, int slot = -1);
    // Serves a person request; false if no storehouse can.
    bool servePerson(const WareRequest& r);
    bool serveSoldier(const WareRequest& r);
    bool serveBuilder(const WareRequest& r);
    // A helper (job 0) or donkey (29) for a road; the game's priority 70.
    void addRoadRequest(u16 road, int job);
    bool serveRoad(const WareRequest& r);
    std::vector<WareRequest> requests_;
    std::array<std::array<u8, 32>, 8> typeProductivity_{};  // the game's +9942: worked out every 400 steps
    void storeTypeProductivity();
    int liveTypeProductivity(int player, int type) const;
    bool putOutProduct(Building& b);
    void endCycle(Building& b);
    std::optional<std::vector<Dir>> offRoadPath(NodePos from, NodePos to, int maxSteps, const std::function<bool(NodePos)>& avoid = {}) const;
    // Soldiers in the field may not step onto a node another soldier stands
    // on (but their opponent's); see tick().
    bool soldierMayEnter(Figure& f, NodePos q, std::unordered_set<int>& soldierAt);
    // Enemy carriers (and donkeys) on node `q` leave their road, lost (the
    // game's rule where soldiers walk and fight).
    void throwOffEnemyCarriers(NodePos q, int player);
    // Military (game_military.cpp).
    void requestSoldiers();
    void soldierArrived(Building& b, int job);
    // Land recomputed; `cause`: a building just occupied or taken, whose
    // neighbours that lose land get the game's letter (not `spared`).
    void updateTerritory(const Building* cause = nullptr, int spared = -1);
    // Fog of war: `player` (0 or 1, the human players) sees every node within
    // `radius` of `center`.
    void reveal(NodePos center, int radius, int player);
    void promoteSoldiers();
    // Military buildings: zone, wanted soldiers, the occupation check.
    void updateZone(Building& b);
    int wantedSoldiers(const Building& b) const;
    void checkOccupation(u16 building);
    // Every 240 steps: storehouses get new helpers and recruit soldiers.
    void recruitRound();
    void startBuildingAnimation(Building& b);
    // Geologists (game_geologist.cpp).
    void sendGeologist(const cmd::SendGeologist& c);
    void geologistReady(u16 id, Figure& f);
    void geologistNextSpot(Figure& f);
    void geologistFinds(Figure& f);
    // Scouts (game_geologist.cpp): from a flag to unseen land within 15, one
    // place after the other, until all of it is seen.
    void sendScout(const cmd::SendScout& c);
    void scoutReady(Figure& f);
    void scoutNextSpot(Figure& f);
    void advanceBuildingAnimations();
    void burnSweep();
    int burnRow_ = 0;
    void attack(const cmd::Attack& a);
    // A helper from the nearest storehouse becomes a road's carrier (with a
    // boat for a sea route); false if none can come.
    bool sendRoadCarrier(u16 road);
    // After a flag split a road: carriers and wares move to the part they are on.
    void applyRoadSplits();
    void interceptAttackers();
    // Soldiers free in the field meet an enemy soldier at or next to their node.
    void fieldMeetings();
    // Soldiers out in the field without an opponent: attackers and chasing interceptors.
    bool freeInField(const Figure& f) const;
    void interceptorHome(Figure& f);
    void interceptorStep(Figure& f);
    // A soldier's task bit: an attacker that met an enemy in the field (it fights as side 1).
    static constexpr u8 kFieldAttacker = 0x80;
    // An attacker walking into a building it has won (taken on arrival).
    static constexpr u8 kEnteringBuilding = 0x40;
    // A defender's target while it waits on its flag for the next attacker.
    static constexpr int kWaitingAtFlag = -2;
    bool attackerNear(const Figure& d) const;
    // The target's flag is taken for an attacker coming to it (someone fights
    // there or a defender is out, or a soldier stands on it).
    bool flagTaken(const Figure& f, const Flag& tf) const;
    bool fightAt(NodePos p) const;
    void soldierReady(u16 id, Figure& f);
    void fightRound(u16 id, Figure& f);
    void captureBuilding(u16 building, Figure& winner);
    void destroyBuilding(u16 building);
    void resolveLandLoss();
    void sendSoldierHome(Figure& f);
    static constexpr int kFightRoundSteps = 16;

    // Ships (game_ships.cpp).
    void computeSeas();
    void updateHarbours();
    void harbourRound();
    void shipsStep();
    bool touchesSea(const Harbour& h, u8 sea) const;
    bool shareSea(const Harbour& a, const Harbour& b) const;
    std::optional<NodePos> landing(const Harbour& h, u8 sea) const;
    // The harbour (record) cheapest to reach by road from a flag, or kNone.
    u16 harbourFrom(int player, u16 flag) const;
    // A person nobody on the island can send: the island's harbour waits for one.
    void notePersonOverseas(int player, u16 flag, int job);
    u16 nextHarbour(u16 harbour) const;
    std::size_t createShip(int player, NodePos at);
    bool planSea(Ship& s, NodePos to);
    void unloadShip(Ship& s, Harbour& h);
    void loadShip(Ship& s, u16 src, u16 dst);
    bool expeditionReady(const Harbour& h) const;
    u16 shipJob(u16 at, u8 sea) const;
    void shipArrived(std::size_t ship);
    void prepareExpedition(const cmd::PrepareExpedition& c);
    void fillExpeditions();
    bool startExpedition(std::size_t ship);
    void expeditionArrived(std::size_t ship);
    void steerShip(const cmd::ShipCommand& c);
    void foundColony(Ship& s);
    // Shipyards in ship mode (game_production.cpp).
    bool shipyardWork(u16 building);
public:
    // Catapults: a stone thrown at an enemy military building lands later.
    struct Shot {
        int player;
        NodePos from, target;
        std::uint64_t lands;
        template <typename A>
        void serialize(A& a) {
            io(a, player), io(a, from), io(a, target), io(a, lands);
        }
    };
private:
    std::vector<Shot> shots_;
public:
    static constexpr int kShotSwing = 22, kShotFlight = 48;  // steps
    // The way a catapult at `home` turns to throw at `at` (0..5, the game's
    // rule on the plain node numbers).
    static int catapultTurn(NodePos home, NodePos at);
private:
    bool catapultWork(u16 building);
    void shotLands(const Shot& s);
public:
    const std::vector<Shot>& shots() const { return shots_; }
    std::uint64_t now() const { return tick_; }
private:
    void shipwrightWorked(Figure& f);
    std::vector<u8> seaId_;  // derived from the terrain (not saved)
    std::vector<u8> landId_; // the same for land
    std::vector<Harbour> harbours_;
    std::vector<Ship> ships_;
    std::array<int, 8> shipsBuilt_{};

    // Animals (game_animals.cpp).
    void placeMapAnimals(const MapFile& map);
    u16 addAnimal(NodePos p, int species);
    void animalReady(u16 id, Figure& f);
    void spawnAnimals();
    int spawnX_ = 0, spawnY_ = 0;
    int growthRow_ = 0;
    int growthCall_ = 0;
    int fieldRow_ = 0, fieldCount_ = 0;
    bool fieldPhase_ = false;

    World world_;
    RoadNetwork network_;
    Figures figures_;
    Rng rng_;
    std::uint64_t tick_ = 0;
    u16 claimCounter_ = 0;  // the next claim order (see Building::claimOrder)
    std::deque<ScheduledCommand> pending_;
    std::vector<World::StartPos> headquarters_;
    std::vector<Building> buildings_;
    std::vector<Ware> wares_;
    std::array<u8, 8> nations_{};
    MissionState mission_;
    std::array<std::array<bool, 5>, 8> found_{};
    std::array<PlayerStatistics, 8> stats_{};
    ClassicMap classicMap_;
    std::array<ClassicAi, 8> classicAi_{};
    friend struct ClassicAccess;
    Objective objective_ = Objective::None;
    int winner_ = -1;
    bool over_ = false;
    void checkObjective();
    void countProduced(int player, int ware);
    void recordStatistics(int scale);
    std::array<PlayerSettings, 8> settings_ = [] {
        std::array<PlayerSettings, 8> a;
        a.fill(PlayerSettings::defaults());
        return a;
    }();
    std::vector<MissionMessage> missionMessages_;
    std::vector<int> missionComputers_;
    std::array<int, 8> missionLeaders_ = {-1, -1, -1, -1, -1, -1, -1, -1};
    std::array<std::array<bool, 32>, 8> allowed_ = [] {
        std::array<std::array<bool, 32>, 8> a{};
        for (auto& p : a) p.fill(true);
        return a;
    }();
    void checkMission();
    bool missionEventDone(MissionEvent& e);
    void setUpMission(const std::vector<RtxCommand>& script, bool setUp);
    MissionEvent* missionEvent(int id);  // each player's nation (map order: Romans, Vikings, Japanese, Africans)
    const Animations* animations_ = nullptr;
    std::vector<SoundEvent> soundEvents_;
    std::vector<Notice> notices_;
    std::array<u8, 8> team_{};
    std::array<u8, 64> allied_{};
    std::vector<Barrier> barriers_;
    // A letter for one of the human players (0 and 1).
    void post(int player, Notice::Kind kind, NodePos pos, int buildingType = -1, int extra = -1) {
        if (player >= 0 && player < 2) notices_.push_back({player, kind, extra, pos, buildingType});
    }
    void post(const Building& b, Notice::Kind kind) { post(b.player, kind, {b.pos[0], b.pos[1]}, b.type); }
};

}  // namespace s2
