// SPDX-License-Identifier: GPL-3.0-or-later
// Missions: setting the game up from a script, and its events.
// See docs/formats/rtx.md.
#include "sim/game.h"

#include "sim/animals.h"
#include "sim/build_quality.h"

#include <unordered_map>

namespace s2 {

MissionEvent* Game::missionEvent(int id) {
    for (MissionEvent& e : mission_.events)
        if (e.id == id) return &e;
    return nullptr;
}

void Game::startMission(const std::vector<RtxCommand>& script) { setUpMission(script, true); }

void Game::setUpMission(const std::vector<RtxCommand>& script, bool setUp) {
    mission_ = MissionState{};
    mission_.active = true;
    mission_.current.fill(0xFF);
    for (auto& p : allowed_) p.fill(false);  // missions allow buildings themselves
    int player = 0;
    std::array<bool, 8> stockSet{};
    auto hq = [&](int p) -> Building* {
        for (Building& b : buildings_)
            if (b.used && b.player == p && b.type == kBuildingHeadquarters) return &b;
        return nullptr;
    };
    auto stock = [&](int p) -> Inventory* {
        Building* b = hq(p);
        if (!b) return nullptr;
        if (!stockSet[static_cast<std::size_t>(p & 7)]) b->stock = Inventory{}, stockSet[static_cast<std::size_t>(p & 7)] = true;  // the mission's stock replaces the start stock
        return &b->stock;
    };
    auto newEvent = [&](const RtxCommand& c, u8 type) -> MissionEvent& {
        mission_.events.push_back({});
        MissionEvent& e = mission_.events.back();
        e.id = static_cast<u8>(c.arg(0));
        e.type = type;
        return e;
    };
    for (const RtxCommand& c : script) {
        const std::string& n = c.name;
        // Carrying on a saved game: the land, its buildings, stocks, animals and
        // the events being watched are the save's.
        if (!setUp && (n == "SET_HOUSE" || n == "ADD_WARE" || n == "ADD_PEOPLE" || n == "ADD_ANIMAL" || n == "MET_ADD_AS_ACT_EVENT" || n == "MET_CLEAR_ACT_EVENTS"))
            continue;
        if (n == "LOAD_MISSION_TEXTS") mission_.textFile = c.arg(0);
        else if (n == "SET_ACT_PLAYER") player = c.arg(0, 0);
        else if (n == "SET_HOUSE") {
            int type = c.arg(0);
            if (type == kBuildingHeadquarters && hq(player)) continue;  // the map's headquarters is already there
            if (type >= 0 && type < kBuildingTypes) addBuilding(player, {c.arg(1), c.arg(2)}, type, true);
        } else if (n == "ADD_WARE") {
            if (Inventory* s = stock(player); s && c.arg(0) >= 0 && c.arg(0) < kWareTypes) s->wares[static_cast<std::size_t>(c.arg(0))] += c.arg(1, 0);
        } else if (n == "ADD_PEOPLE") {
            if (Inventory* s = stock(player); s && c.arg(0) >= 0 && c.arg(0) < kJobTypes) s->people[static_cast<std::size_t>(c.arg(0))] += c.arg(1, 0);
        } else if (n == "ENABLE_HOUSE" || n == "DISABLE_HOUSE") {
            for (auto& p : allowed_) p[static_cast<std::size_t>(c.arg(0) & 31)] = n == "ENABLE_HOUSE";
        } else if (n == "ENABLE_ALL_HOUSES") {
            for (auto& p : allowed_) p.fill(true);
        } else if (n == "ADD_ANIMAL") {
            for (int i = 0; i < c.arg(1, 0); ++i) addAnimal(world_.wrap(c.arg(2), c.arg(3)), c.arg(0) % kAnimalSpecies);
        } else if (n == "GLOBAL_SET_BOBS") {
            mission_.bobs = c.arg(0);
        } else if (n == "GLOBAL_SET_HQ_BOBS") {
            mission_.hqBobs = {c.arg(0), c.arg(1), c.arg(2)};
        } else if (n == "GLOBAL_SET_COMPUTER_ALLIANCE") {
            setAlliance(c.arg(0), c.arg(1));
        } else if (n == "GLOBAL_SET_COMPUTER_BARRIER") {
            if (barriers_.size() < 10) barriers_.push_back({c.arg(0), c.arg(1), c.arg(2)});
        } else if (n == "GLOBAL_ADD_COMPUTER_PLAYER") {
            missionComputers_.push_back(c.arg(0));
            if (setUp) missionLeaders_[static_cast<std::size_t>(c.arg(0) & 7)] = c.arg(1, 0);  // (a save keeps its own)
        } else if (n == "MET_POSITION_OCCUPIED" || n == "MET_POSITION_EXPLORED") {
            MissionEvent& e = newEvent(c, n == "MET_POSITION_OCCUPIED" ? MissionEvent::PositionOccupied : MissionEvent::PositionExplored);
            e.next = static_cast<u8>(c.arg(1)), e.a = c.arg(2), e.b = c.arg(3), e.textA = static_cast<s16>(c.arg(4)), e.textB = static_cast<s16>(c.arg(5)), e.c = c.arg(6, 0);
        } else if (n == "MET_END_EVENT") {
            MissionEvent& e = newEvent(c, MissionEvent::End);
            e.next = static_cast<u8>(c.arg(1)), e.a = c.arg(2);
            for (std::size_t k = 0; k < 4; ++k) e.follow[k] = static_cast<u8>(c.arg(3 + k));
            e.textA = static_cast<s16>(c.arg(7)), e.textB = static_cast<s16>(c.arg(8));
        } else if (n == "MET_HOUSE_AMOUNT" || n == "MET_PEOPLE_AMOUNT" || n == "MET_WARE_AMOUNT") {
            u8 type = n == "MET_HOUSE_AMOUNT" ? MissionEvent::HouseAmount : n == "MET_PEOPLE_AMOUNT" ? MissionEvent::PeopleAmount : MissionEvent::WareAmount;
            MissionEvent& e = newEvent(c, type);
            e.next = static_cast<u8>(c.arg(1)), e.a = c.arg(2), e.b = c.arg(3), e.textA = static_cast<s16>(c.arg(4)), e.textB = static_cast<s16>(c.arg(5));
        } else if (n == "MET_LAND_SIZE" || n == "MET_CONTACT_TO_PLAYER") {
            MissionEvent& e = newEvent(c, n == "MET_LAND_SIZE" ? MissionEvent::LandSize : MissionEvent::ContactToPlayer);
            e.next = static_cast<u8>(c.arg(1)), e.a = c.arg(2), e.textA = static_cast<s16>(c.arg(3)), e.textB = static_cast<s16>(c.arg(4));
        } else if (n.rfind("MET_FOUND_", 0) == 0 || n == "MET_DIRECT_EVENT") {
            static constexpr std::pair<const char*, u8> kKinds[] = {{"MET_FOUND_GOLD", MissionEvent::FoundGold}, {"MET_FOUND_IRON", MissionEvent::FoundIron},
                                                                    {"MET_FOUND_COAL", MissionEvent::FoundCoal}, {"MET_FOUND_GRANITE", MissionEvent::FoundGranite},
                                                                    {"MET_FOUND_WATER", MissionEvent::FoundWater}, {"MET_DIRECT_EVENT", MissionEvent::Direct}};
            u8 type = MissionEvent::Direct;
            for (auto [name, t] : kKinds)
                if (n == name) type = t;
            MissionEvent& e = newEvent(c, type);
            e.next = static_cast<u8>(c.arg(1)), e.textA = static_cast<s16>(c.arg(2)), e.textB = static_cast<s16>(c.arg(3));
        } else if (n == "MET_SET_MAP_ELEMENT") {
            MissionEvent& e = newEvent(c, MissionEvent::SetMapElement);
            e.a = c.arg(1), e.b = c.arg(2), e.c = c.arg(3);
        } else if (n == "MET_HOUSE_ENABLING") {
            if (MissionEvent* e = missionEvent(c.arg(0)))
                for (std::size_t k = 0; k < 6; ++k) e->enable[k] = static_cast<u8>(c.arg(1 + k));
        } else if (n == "MET_SET_FINAL_EVENT") {
            if (MissionEvent* e = missionEvent(c.arg(0))) {
                e->final = true;
                for (std::size_t k = 0; k < 3; ++k) e->unlock[k] = static_cast<u16>(c.arg(1 + k));
            }
        } else if (n == "MET_ADD_AS_ACT_EVENT") {
            for (u8& slot : mission_.current)
                if (slot == 0xFF) {
                    slot = static_cast<u8>(c.arg(0));
                    break;
                }
        } else if (n == "MET_CLEAR_ACT_EVENTS") {
            mission_.current.fill(0xFF);
        }
        // GLOBAL_SET_MAP / BOBS / PATTERN / PALETTE / MAPBOBS / HQ_BOBS choose the map and its
        // graphics (handled by the app); COMPUTER_BARRIER / ALLIANCE and the FM_ commands are
        // not used yet.
    }
    if (setUp) updateBuildQualityAll(world_);
}

bool Game::continueMission(const std::vector<RtxCommand>& script, const OriginalSave& save) {
    if (save.transport.events.records.empty()) return false;
    // The script is the save's if every event the save still has is one of
    // the script's (same kind and story text).
    const MissionState before = mission_;
    const auto beforeAllowed = allowed_;
    const auto beforeComputers = missionComputers_;
    setUpMission(script, false);
    std::array<bool, 256> pending{};
    bool match = true;
    for (const auto& [index, r] : save.transport.events.records) {
        const MissionEvent* e = missionEvent(r[0]);
        const s16 text = static_cast<s16>(r[2] | r[3] << 8);
        if (!e || e->type != r[1] || e->textA != text) match = false;
        pending[r[0]] = true;
    }
    if (!match) {
        mission_ = before, allowed_ = beforeAllowed, missionComputers_ = beforeComputers;
        return false;
    }
    // What already happened: its buildings are allowed, and it is gone.
    for (const MissionEvent& e : mission_.events)
        if (!pending[e.id])
            for (u8 t : e.enable)
                if (t != 0xFF) allowed_[0][t & 31] = true;
    std::erase_if(mission_.events, [&](const MissionEvent& e) { return !pending[e.id]; });
    // An end event's count so far (record byte 25), and the events being watched.
    std::unordered_map<u16, u8> idOf;
    for (const auto& [index, r] : save.transport.events.records) {
        idOf[index] = r[0];
        if (MissionEvent* e = missionEvent(r[0]); e && e->type == MissionEvent::End) e->counter = r[25];
    }
    mission_.current.fill(0xFF);
    std::size_t k = 0;
    for (u8 i : save.transport.activeEvents)
        if (auto it = idOf.find(i); i != 0xFF && it != idOf.end() && k < mission_.current.size()) mission_.current[k++] = it->second;
    return true;
}

// Has the event's condition come true (for player 0, the human player)?
bool Game::missionEventDone(MissionEvent& e) {
    constexpr int kPlayer = 0;
    auto storeSum = [&](bool wares, int index) {
        int n = 0;
        for (const Building& b : buildings_)
            if (isStorehouse(b) && b.player == kPlayer)
                n += wares ? b.stock.wares[static_cast<std::size_t>(index % kWareTypes)] : b.stock.people[static_cast<std::size_t>(index % kJobTypes)];
        return n;
    };
    switch (e.type) {
        case MissionEvent::End: return e.counter >= e.a;
        case MissionEvent::PositionOccupied: return world_.owner(world_.wrap(e.a, e.b)) == kPlayer;
        case MissionEvent::PositionExplored: return world_.seen(world_.wrap(e.a, e.b), kPlayer);
        case MissionEvent::WareAmount: {
            // The game counts every ware the player has: in storehouses, on
            // the way, and in buildings (inputs and products).
            const int ware = e.a % kWareTypes;
            int n = storeSum(true, ware);
            for (const Ware& w : wares_) n += w.used && w.player == kPlayer && w.type == ware;
            for (const Building& b : buildings_) {
                if (!b.used || b.player != kPlayer || isStorehouse(b)) continue;
                for (u8 o : b.outputs) n += o == ware;
                const BuildingTypeInfo& info = buildingType(b.type);
                for (int k = 0; k < 4; ++k)
                    if (info.input(k) == ware) n += b.inputs[static_cast<std::size_t>(k)];
            }
            return n >= e.b;
        }
        case MissionEvent::PeopleAmount: {
            // The game counts every person of the job: in storehouses, out on
            // the way, at work and in military buildings.
            const int job = e.a % kJobTypes;
            int n = storeSum(false, job);
            for (const Figure& f : figures_.all())
                if (f.used && f.player == kPlayer && f.job != FigureJob::Animal && static_cast<int>(f.job) == job) ++n;
            for (const Building& b : buildings_) {
                if (!b.used || b.player != kPlayer || !b.finished) continue;
                if (b.workerHome && buildingType(b.type).workerJob() == job) ++n;
                if (job >= kJobPrivate && job <= kJobGeneral && !isStorehouse(b)) n += b.soldiers[static_cast<std::size_t>(job - kJobPrivate)];
            }
            return n >= e.b;
        }
        case MissionEvent::HouseAmount: {
            int n = 0;
            for (const Building& b : buildings_) n += b.used && b.finished && b.player == kPlayer && b.type == e.a;
            return n >= e.b;
        }
        case MissionEvent::LandSize: {
            int n = 0;
            for (int y = 0; y < world_.height(); ++y)
                for (int x = 0; x < world_.width(); ++x) n += world_.owner({x, y}) == kPlayer;
            return n >= e.a;
        }
        // Found: one of the player's geologists put up such a sign.
        case MissionEvent::FoundIron: return found(kPlayer, 0);
        case MissionEvent::FoundGold: return found(kPlayer, 1);
        case MissionEvent::FoundCoal: return found(kPlayer, 2);
        case MissionEvent::FoundGranite: return found(kPlayer, 3);
        case MissionEvent::FoundWater: return found(kPlayer, 4);
        case MissionEvent::Direct: return true;
        case MissionEvent::SetMapElement:
            world_.setObject(world_.wrap(e.a, e.b), static_cast<u16>(e.c | 0xC800));
            updateBuildQualityNeighbourhood(world_, world_.wrap(e.a, e.b));
            return true;
        case MissionEvent::ContactToPlayer: {
            // Contact: the player has seen land of that player.
            for (int y = 0; y < world_.height(); ++y)
                for (int x = 0; x < world_.width(); ++x)
                    if (world_.owner({x, y}) == e.a && world_.seen({x, y}, kPlayer)) return true;
            return false;
        }
        default: return false;
    }
}

// The game's event check, every 20 steps: each watched event whose condition
// has come true shows its texts, allows its buildings, counts for its next
// event, starts the events that follow (end events) and is no longer watched;
// the final one wins the mission.
// As in the game, a story text waits while another is shown (the game is
// paused then): an event with a text stays watched until no message is
// open. A message counts as open until the app has taken it.
void Game::checkMission() {
    bool open = !missionMessages_.empty();
    for (u8& slot : mission_.current) {
        if (slot == 0xFF) continue;
        MissionEvent* e = missionEvent(slot);
        if (!e) {
            slot = 0xFF;
            continue;
        }
        if (!missionEventDone(*e)) continue;
        if (e->textA != -1) {
            if (open) continue;
            missionMessages_.push_back({e->textA, e->textB, e->type == MissionEvent::End && e->final});
            open = true;
        }
        for (u8 t : e->enable)
            if (t != 0xFF && !allowed_[0][t & 31]) {
                allowed_[0][t & 31] = true;
                NodePos at{0, 0};
                for (const auto& hq : headquarters_)
                    if (hq.player == 0) at = hq.pos;
                post(0, Notice::NewBuildingType, at, t & 31);
            }
        if (e->next != 0xFF)
            if (MissionEvent* n = missionEvent(e->next)) ++n->counter;
        slot = 0xFF;
        if (e->type == MissionEvent::End) {
            for (u8 f : e->follow)
                if (f != 0xFF)
                    for (u8& s : mission_.current)
                        if (s == 0xFF) {
                            s = f;
                            break;
                        }
            if (e->final) {
                mission_.won = true;
                for (u16 m : e->unlock) mission_.unlocked.push_back(m);
            }
        }
    }
}

}  // namespace s2
