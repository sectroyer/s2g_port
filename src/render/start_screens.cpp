// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/start_screens.h"

#include "core/text_encoding.h"
#include "render/port_texts.h"

#include "core/vfs.h"
#include "formats/iff.h"
#include "render/sprite_cache.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <cstdio>

namespace s2 {

namespace {

constexpr int kBackGreen = 6, kBackStone = 0, kBackRed = 2;  // the game's menu buttons (IO.DAT pairs)

// Button ids.
enum : int {
    kCampaign = 1, kContinue, kLoad, kFreeGame, kQuit, kBack, kStart, kObjective, kCredits, kIntro, kOptions, kResolution, kPlayChapter, kChooseChapter, kChaptersBack,
    kWorld = 30, kWorldStart = 31,
    kChapter = 100, kMapItem = 1000, kPlayerItem = 300, kLeaderItem = 320, kMapGroup = 340, kMapPrev = 350, kMapNext = 351,
    kModeItem = 360, kScenario = 370, kAlliances, kStock, kExploration, kStartPos, kMapOk, kMapBack, kMapUp, kMapDown,
    kNetwork = 400, kNetHost, kNetJoin, kNetAddress, kNetBack, kNetGame = 420, kSaveItem = 800,
};

std::string gameText(const TextArchive* t, int i) {
    if (t && i >= 0 && static_cast<std::size_t>(i) < t->strings.size() && t->strings[static_cast<std::size_t>(i)]) return *t->strings[static_cast<std::size_t>(i)];
    return {};
}

// A game text with its one number filled in (%d or %ld).
std::string withNumber(std::string s, int n) {
    for (const char* f : {"%ld", "%d"})
        if (auto p = s.find(f); p != std::string::npos) return s.replace(p, std::char_traits<char>::length(f), std::to_string(n));
    return s;
}

StartScreens::Action actionOf(StartScreens::Action::Kind k) {
    StartScreens::Action a;
    a.kind = k;
    return a;
}

bool hit(SDL_FRect r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

}  // namespace

StartScreens::StartScreens(SDL_Renderer* renderer, const Vfs& vfs) : renderer_(renderer), vfs_(vfs) {}

StartScreens::~StartScreens() {
    for (auto& [n, t] : pictures_)
        if (t) SDL_DestroyTexture(t);
    if (worldTex_) SDL_DestroyTexture(worldTex_);
}

void StartScreens::show(Screen s) {
    screen_ = s;
    // The world campaign always has a continent chosen (the last one, Europe at first).
    if (s == Screen::World && (continent_ < 0 || !open(continent_))) continent_ = 0, worldDirty_ = true;
    if (s == Screen::FreeGame && maps_.empty()) loadMaps();
    if (s == Screen::Credits) {
        if (creditPages_.empty()) loadCredits();
        creditPage_ = 0;
    }
}

void StartScreens::loadCredits() {
    for (int i = 0; i < 100; ++i) {
        char path[40];
        std::snprintf(path, sizeof path, "DATA/TXT2/CREDIT%02d.ENG", i);
        auto d = vfs_.tryRead(path);
        if (!d) break;
        std::vector<std::string> lines{std::string()};
        for (u8 c : *d) {
            if (c == '\r') continue;
            if (c == '\n') lines.emplace_back();
            else lines.back() += static_cast<char>(c);
        }
        creditPages_.push_back(std::move(lines));
    }
    if (auto d = vfs_.tryRead("GFX/PALETTE/PAL5.BBM")) {
        try {
            creditPalette_ = parseIff(*d).palette;
        } catch (...) {
        }
    }
    if (auto d = vfs_.tryRead("DATA/CREDITS.LST")) {
        try {
            creditPictures_ = parseLst(*d);
        } catch (...) {
        }
    }
}

// The unlimited play maps, in the game's three lists: the old ones (MAPS3),
// the new ones (the world, MAPS2, and the Gold Edition's, MAPS4) and the own
// ones (WORLDS, where the editor keeps them). Only their headers are read.
void StartScreens::loadMaps() {
    // The game's three lists: old maps (DATA/MAPS3), new maps (DATA/MAPS4) and
    // own maps (WORLDS); the world campaign's (DATA/MAPS2) are not offered.
    // The editor's own saves (in the user's folder) come with the own maps.
    std::vector<std::string> saved;
    std::error_code ec;
    if (!ownWorlds_.empty())
        for (const auto& e : fs::directory_iterator(ownWorlds_, ec)) {
            std::string ext = e.path().extension().string();
            for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (ext == ".swd") saved.push_back(e.path().string());
        }
    std::sort(saved.begin(), saved.end());
    for (const char* dir : {"DATA/MAPS3", "DATA/MAPS4", "WORLDS", ""}) {
        const bool own = std::string(dir).empty();
        const int group = std::string(dir) == "DATA/MAPS3" ? 0 : std::string(dir) == "DATA/MAPS4" ? 1 : 2;
        std::vector<std::string> files = own ? saved : vfs_.list(dir);
        if (!own) std::sort(files.begin(), files.end());
        for (const std::string& f : files) {
            std::string path = own ? f : std::string(dir) + "/" + f;
            Bytes d;
            try {
                if (own) {
                    std::ifstream in(fs::path(path), std::ios::binary);
                    d.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                } else {
                    d = vfs_.read(path);
                }
            } catch (...) {
                continue;
            }
            if (d.size() < 2352 || std::string(d.begin(), d.begin() + 10) != "WORLD_V1.0") continue;
            MapEntry m;
            m.path = path;
            m.group = group;
            for (std::size_t i = 10; i < 34 && d[i]; ++i) m.title += static_cast<char>(d[i]);
            for (std::size_t i = 36; i < 56 && d[i]; ++i) m.author += static_cast<char>(d[i]);
            // The dimensions at 2342 are the reliable ones (see docs/formats/map.md).
            m.width = d[2348] | d[2349] << 8;
            m.height = d[2350] | d[2351] << 8;
            for (std::size_t p = 0; p < 7; ++p) {
                int hx = d[56 + 2 * p] | d[57 + 2 * p] << 8;
                m.hasPlayer[p] = hx != 0xFFFF;
                m.nation[p] = d[85 + p] & 3;
                m.players += m.hasPlayer[p];
            }
            maps_.push_back(std::move(m));
        }
    }
    if (!maps_.empty()) pickMap(0);
}

std::vector<int> StartScreens::mapsShown() const {
    std::vector<int> v;
    for (std::size_t i = 0; i < maps_.size(); ++i)
        if (maps_[i].group == mapGroup_) v.push_back(static_cast<int>(i));
    return v;
}

// A map's players, each with a leader of the map's nation for it; the
// first is the human player, the others computers.
void StartScreens::pickMap(int i) {
    selectedMap_ = i;
    const MapEntry& m = maps_[static_cast<std::size_t>(i)];
    inGame_ = m.hasPlayer;
    for (std::size_t p = 0; p < 7; ++p) leaders_[p] = 3 * m.nation[p] + static_cast<int>(p % 3), modes_[p] = p == 0 ? 0 : 2;
}

namespace {
// The leaders' portraits (IO.DAT 233 + n, as the statistics show them).
constexpr int kPortrait[12] = {30, 18, 19, 28, 23, 22, 21, 20, 27, 25, 29, 24};
// The map choice window (title 359), 213 x 278, centred on the picture.
constexpr SDL_FRect kMapWin{(640 - 213) / 2.0f, (480 - 278) / 2.0f, 213, 278};
constexpr float kMapRow = 11;
constexpr int kMapRows = 15;  // the list (16, 25) 74 x 172
SDL_FRect inMapWin(SDL_FRect r) { return {kMapWin.x + r.x, kMapWin.y + r.y, r.w, r.h}; }
}  // namespace

// The game's setup screen: per player row y 90 + 30 i the colour (30, 20 x
// 20), "Player n" (50, 100 wide), in game (155, 40 x 20: io014 / io022),
// the leader (230, 130 wide) with the portrait (375 / 385, 36 x 47, 14
// higher), the mode (440, 100 wide: a button for the first two players);
// the options in three columns (x 40, 230, 420; 170 wide): scenario and
// alliances, goal and wares, exploration and start position (labels at y
// 320 and 360, buttons at 340 and 380); start (40, 414) and back (420, 414).
std::vector<StartScreens::Item> StartScreens::freeGameItems() const {
    std::vector<Item> v;
    if (mapWindow_) {
        v.push_back({inMapWin({114, 25, 83, 20}), kMapGroup + 2});  // own maps (575)
        v.push_back({inMapWin({114, 47, 83, 20}), kMapGroup + 0});  // old maps (576)
        v.push_back({inMapWin({114, 69, 83, 20}), kMapGroup + 1});  // new maps (577)
        if (netRole_ == NetRole::Host) v.push_back({inMapWin({114, 91, 83, 20}), kMapGroup + 3});  // the port's: saved games
        v.push_back({inMapWin({114, 133, 83, 30}), kMapOk});
        v.push_back({inMapWin({114, 165, 83, 30}), kMapBack});
        // The scroll bar beside the list (94, 25), 172 high: its ends.
        v.push_back({inMapWin({94, 25, 16, 16}), kMapUp});
        v.push_back({inMapWin({94, 181, 16, 16}), kMapDown});
        if (mapGroup_ == 3) {
            for (int r = 0; r < kMapRows && mapTop_ + r < static_cast<int>(saves_.size()); ++r)
                v.push_back({inMapWin({16, 25 + kMapRow * static_cast<float>(r), 74, kMapRow}), kSaveItem + mapTop_ + r});
            return v;
        }
        const std::vector<int> shown = mapsShown();
        for (int r = 0; r < kMapRows && mapTop_ + r < static_cast<int>(shown.size()); ++r)
            v.push_back({inMapWin({16, 25 + kMapRow * static_cast<float>(r), 74, kMapRow}), kMapItem + shown[static_cast<std::size_t>(mapTop_ + r)]});
        return v;
    }
    const int players = netRole_ == NetRole::Guest ? netPlayers_ : maps_.empty() ? 0 : maps_[static_cast<std::size_t>(selectedMap_)].players;
    for (int p = 0; p < std::min(players, 7); ++p) {
        const float y = 90 + 30.0f * static_cast<float>(p);
        v.push_back({{155, y, 40, 20}, kPlayerItem + p});
        if (!inGame_[static_cast<std::size_t>(p)]) continue;
        v.push_back({{230, y, 130, 20}, kLeaderItem + p});
        // The game: a button for the first two; network play: for everyone.
        if (p < 2 || netRole_ != NetRole::None) v.push_back({{440, y, 100, 20}, kModeItem + p});
    }
    v.push_back({{40, 340, 170, 20}, kScenario});
    v.push_back({{40, 380, 170, 20}, kAlliances});
    v.push_back({{230, 340, 170, 20}, kObjective});
    v.push_back({{230, 380, 170, 20}, kStock});
    v.push_back({{420, 340, 170, 20}, kExploration});
    v.push_back({{420, 380, 170, 20}, kStartPos});
    if (netRole_ != NetRole::Guest) v.push_back({{40, 414, 170, 20}, kStart});  // a joined device waits for the host
    v.push_back({{420, 414, 170, 20}, kBack});
    return v;
}

void StartScreens::setSavedPlayers(const std::array<bool, 7>& inGame, const std::array<bool, 7>& people) {
    inGame_ = inGame;
    for (std::size_t p = 1; p < 7; ++p) netSlots_[p] = people[p];  // people before: on other devices again
}

std::string StartScreens::modeLabel(int p, const TextArchive* names) const {
    const auto i = static_cast<std::size_t>(p);
    if (netRole_ == NetRole::None) return gameText(names, 170 + modes_[i]);
    switch (netKinds_[i]) {
        case net::Slot::Host:
        case net::Slot::Joined: return netNames_[i].empty() ? gameText(names, 170) : netNames_[i];
        case net::Slot::Open: return portText(PortText::NetworkPlayer, polish_);
        default: return gameText(names, 172);
    }
}

void StartScreens::setNetLobby(const net::Lobby& l, int mySlot) {
    netMe_ = mySlot;
    for (std::size_t p = 0; p < 7; ++p) {
        const net::Slot& s = l.slots[p];
        netKinds_[p] = s.kind;
        netNames_[p] = utf8ToGameText(s.name);
        if (netRole_ == NetRole::Guest) {
            inGame_[p] = s.kind != net::Slot::Out;
            if (s.leader >= 0 && s.leader < 12) leaders_[p] = s.leader;
        } else if (s.kind == net::Slot::Joined) {
            netSlots_[p] = true;
            if (s.leader >= 0 && s.leader < 12) leaders_[p] = s.leader;  // chosen on that device
        }
    }
    if (netRole_ == NetRole::Guest) {
        netTitle_ = l.mapTitle, netPlayers_ = l.mapPlayers;
        objective_ = l.objective, alliances_ = l.alliances;
        stockLevel_ = l.startGoods <= 1 ? 0 : l.startGoods / 2;
        exploration_ = l.exploration, inOrder_ = !l.randomStart;
    }
}

void StartScreens::fillLobby(net::Lobby& l, const std::string& hostName) const {
    if (maps_.empty()) return;
    const MapEntry& m = maps_[static_cast<std::size_t>(selectedMap_)];
    l.map = m.path, l.mapTitle = m.title, l.mapPlayers = static_cast<u8>(std::min(m.players, 7));
    for (std::size_t p = 0; p < 7; ++p) {
        net::Slot& s = l.slots[p];
        const auto leader = static_cast<s8>(leaders_[p]);
        if (!inGame_[p] || static_cast<int>(p) >= m.players) s = {net::Slot::Out, {}, -1};
        else if (p == 0) s = {net::Slot::Host, hostName, leader};  // the host plays the first player, as the game's human does
        else if (!netSlots_[p]) s = {net::Slot::Computer, {}, leader};
        else if (s.kind != net::Slot::Joined) s = {net::Slot::Open, {}, leader};
        else if (s.leader < 0) s.leader = leader;
    }
    l.saved = savePick_ >= 0;
    if (l.saved) l.mapTitle = saves_[static_cast<std::size_t>(savePick_)].title, l.map = saves_[static_cast<std::size_t>(savePick_)].map;
    l.objective = static_cast<u8>(objective_), l.alliances = static_cast<u8>(alliances_);
    l.startGoods = static_cast<u8>(stockLevel_ == 0 ? 1 : 2 * stockLevel_);
    l.exploration = exploration_, l.randomStart = !inOrder_;
}

void StartScreens::drawFreeGame(Ui& ui, const TextArchive* texts, const TextArchive* names, float sw, float sh) {
    // Drawn in the picture's pixels: the UI scaled as the picture is.
    const float k = std::min(sw / 640.0f, sh / 480.0f), ox = (sw - 640 * k) / 2 / k, oy = (sh - 480 * k) / 2 / k;
    const float old = ui.scale();
    ui.setScale(old * k);
    auto at = [&](SDL_FRect r) { return SDL_FRect{ox + r.x, oy + r.y, r.w, r.h}; };
    auto centred = [&](SDL_FRect r, const std::string& t, Ui::FontSize f = Ui::FontSize::Normal) {
        const SDL_FRect a = at(r);
        ui.text(a.x + (a.w - ui.textWidth(t, f)) / 2, a.y + (a.h - (f == Ui::FontSize::Large ? 14.0f : 11.0f)) / 2, t, f);
    };
    centred({70, 20, 500, 20}, gameText(texts, 348), Ui::FontSize::Large);
    centred({100, 70, 150, 20}, gameText(texts, 350));
    centred({230, 70, 130, 20}, gameText(texts, 351));
    centred({440, 70, 100, 20}, gameText(texts, 352));
    const MapEntry* m = maps_.empty() || netRole_ == NetRole::Guest ? nullptr : &maps_[static_cast<std::size_t>(selectedMap_)];
    const int rows = netRole_ == NetRole::Guest ? netPlayers_ : m ? m->players : 0;
    for (int p = 0; p < std::min(rows, 7); ++p) {
        const float y = 90 + 30.0f * static_cast<float>(p);
        // The player's colour from the picture's own palette (129 + 4 p).
        if (auto pal = palettes_.find(15); pal != palettes_.end()) {
            const Rgb c = pal->second.colors[static_cast<std::size_t>(129 + 4 * p)];
            const SDL_FRect r = at({30, y, 20, 20}), d{r.x * ui.scale(), r.y * ui.scale(), r.w * ui.scale(), r.h * ui.scale()};
            SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, 255);
            SDL_RenderFillRect(renderer_, &d);
        } else ui.fill(at({30, y, 20, 20}), 129 + 4 * p);
        centred({50, y, 100, 20}, withNumber(gameText(texts, 349), p + 1));
        if (!inGame_[static_cast<std::size_t>(p)]) continue;
        const int l = leaders_[static_cast<std::size_t>(p)];
        if (l >= 0 && l < 12) ui.ioIcon(233 + kPortrait[l], at({375 + 10.0f * static_cast<float>(p & 1), y - 14, 36, 47}));
        if (p >= 2 && netRole_ == NetRole::None) centred({440, y, 100, 20}, gameText(names, 170 + modes_[static_cast<std::size_t>(p)]));
    }
    auto label = [&](int id) -> std::string {
        if (id >= kPlayerItem && id < kPlayerItem + 7) return {};
        if (id >= kLeaderItem && id < kLeaderItem + 7) return gameText(names, 250 + leaders_[static_cast<std::size_t>(id - kLeaderItem)]);
        if (id >= kModeItem && id < kModeItem + 7) return modeLabel(id - kModeItem, names);
        switch (id) {
            case kScenario:
                if (netRole_ == NetRole::Guest) return netTitle_.size() && netTitle_[0] == '\'' ? netTitle_ : "'" + netTitle_ + "'";
                if (savePick_ >= 0) return saves_[static_cast<std::size_t>(savePick_)].title;  // 'title'-H:MM, as the slots show it
                return m ? "'" + m->title + "'" : std::string{};
            case kAlliances: return gameText(texts, 430 + alliances_);
            case kObjective: return gameText(texts, 385 + objective_);
            case kStock: return gameText(texts, 426 + stockLevel_);
            case kExploration: return gameText(texts, exploration_ ? 418 : 419);
            case kStartPos: return gameText(texts, inOrder_ ? 420 : 421);
            case kStart: return gameText(texts, 353);
            case kBack: return gameText(texts, 354);
            default: return {};
        }
    };
    const std::vector<Item> items = freeGameItems();
    if (!mapWindow_)
        for (const Item& it : items) {
            const int back = it.id == kStart ? kBackGreen : it.id == kBack ? kBackRed : kBackStone;
            ui.button(at(it.r), back, false, false, isPressed(it.id));
            if (it.id >= kPlayerItem && it.id < kPlayerItem + 7) ui.ioIcon(inGame_[static_cast<std::size_t>(it.id - kPlayerItem)] ? 32 : 40, at(it.r));
            else centred(it.r, label(it.id));
        }
    if (!mapWindow_) {
        static constexpr std::array<std::pair<SDL_FRect, int>, 6> kLabels = {{{{40, 320, 170, 20}, 357}, {{40, 360, 170, 20}, 429},
                                                                             {{230, 320, 170, 20}, 384}, {{230, 360, 170, 20}, 425},
                                                                             {{420, 320, 170, 20}, 423}, {{420, 360, 170, 20}, 424}}};
        for (const auto& [r, t] : kLabels) centred(r, gameText(texts, t));
        if (netRole_ == NetRole::Guest) centred({40, 414, 170, 20}, portText(PortText::HostStarts, polish_));
        if (netRole_ != NetRole::None && !netStatus_.empty()) centred({70, 440, 500, 20}, netStatus_);
    } else {
        // The map choice: the list of the tab's maps on the left with its
        // scroll buttons, the tabs, Ok and back on the right, the chosen
        // map's name, author, size and players below.
        const SDL_FRect f = at(kMapWin);
        ui.window(f, gameText(texts, 359));
        const std::vector<int> shown = mapsShown();
        for (const Item& it : items) {
            const SDL_FRect r = at(it.r);
            if (it.id >= kSaveItem && it.id < kMapItem) {
                const int i = it.id - kSaveItem;
                if (i == savePick_) ui.fill(r, 0x4C);
                ui.text(r.x + 2, r.y + 1, saves_[static_cast<std::size_t>(i)].title, Ui::FontSize::Small);
                continue;
            }
            if (it.id >= kMapItem) {
                const int i = it.id - kMapItem;
                if (i == selectedMap_) ui.fill(r, 0x4C);
                const std::string& t = maps_[static_cast<std::size_t>(i)].title;
                ui.text(r.x + 2, r.y + 1, t, Ui::FontSize::Small);
                continue;
            }
            const bool tab = it.id >= kMapGroup && it.id < kMapGroup + 4;
            ui.button(r, kBackStone, tab && it.id - kMapGroup == mapGroup_, false, isPressed(it.id));
            static constexpr int kTabText[3] = {576, 577, 575};
            if (tab) centred(it.r, it.id == kMapGroup + 3 ? portText(PortText::SavedGames, polish_) : gameText(texts, kTabText[it.id - kMapGroup]));
            else if (it.id == kMapOk) centred(it.r, gameText(texts, 382));
            else if (it.id == kMapBack) centred(it.r, gameText(texts, 383));
            else ui.ioIcon(it.id == kMapUp ? 38 : 39, r);
        }
        if (m) {
            // The game's four lines: 'name', author, width and height (579, 580), players
            // (the game writes "Players" / "Spieler" itself).
            char size[96];
            std::snprintf(size, sizeof size, "%s:%d %s:%d", gameText(texts, 579).c_str(), m->width, gameText(texts, 580).c_str(), m->height);
            const std::string lines[4] = {"'" + m->title + "'", gameText(texts, 578) + ": " + m->author, size, "Players: " + std::to_string(m->players)};
            for (int i = 0; i < 4; ++i) {
                const SDL_FRect r = at(inMapWin({16, 197 + 15.0f * static_cast<float>(i), 181, 20}));
                ui.text(r.x, r.y + 2, lines[i], Ui::FontSize::Small);
            }
        }
    }
    ui.setScale(old);
}

std::optional<StartScreens::Action> StartScreens::clickFreeGame(float x, float y) {
    for (const Item& it : freeGameItems()) {
        if (!hit(it.r, x, y)) continue;
        const int id = it.id;
        if (mapWindow_) {
            const int n = static_cast<int>(mapsShown().size());
            if (id >= kSaveItem && id < kMapItem) {
                // A saved game: its map's setup, the players as the app finds them in it.
                savePick_ = id - kSaveItem;
                const std::string& mp = saves_[static_cast<std::size_t>(savePick_)].map;
                for (std::size_t j = 0; j < maps_.size(); ++j)
                    if (SDL_strcasecmp(maps_[j].path.c_str(), mp.c_str()) == 0) pickMap(static_cast<int>(j));
            } else if (id >= kMapItem) {
                pickMap(id - kMapItem);
                savePick_ = -1;
            } else if (id >= kMapGroup && id < kMapGroup + 4) mapGroup_ = id - kMapGroup, mapTop_ = 0;
            else if (id == kMapUp) mapTop_ = std::max(0, mapTop_ - 1);
            else if (id == kMapDown) mapTop_ = std::max(0, std::min(mapTop_ + 1, n - kMapRows));
            else if (id == kMapOk) mapWindow_ = false;
            else if (id == kMapBack) {
                mapWindow_ = false;
                savePick_ = saveBefore_;
                if (mapBefore_ != selectedMap_) pickMap(mapBefore_);
                mapGroup_ = maps_[static_cast<std::size_t>(selectedMap_)].group;
            }
            return std::nullopt;
        }
        if (netRole_ == NetRole::Guest) {
            // A joined device: its own leader, and leaving.
            if (id == kLeaderItem + netMe_) {
                auto& l = leaders_[static_cast<std::size_t>(netMe_)];
                l = (l + 1) % 12;
                Action a = actionOf(Action::Kind::NetLeader);
                a.leader = l;
                return a;
            }
            if (id == kBack) return actionOf(Action::Kind::NetLeave);
            return std::nullopt;
        }
        if (netRole_ == NetRole::Host && id >= kModeItem && id < kModeItem + 7) {
            // Computer or a player on another device (one who joined stays until the place is taken away).
            const auto p = static_cast<std::size_t>(id - kModeItem);
            if (p != 0) netSlots_[p] = !netSlots_[p];
            return std::nullopt;
        }
        if (netRole_ == NetRole::Host && ((id >= kLeaderItem && id < kLeaderItem + 7 && netKinds_[static_cast<std::size_t>(id - kLeaderItem)] == net::Slot::Joined)))
            return std::nullopt;  // chosen on the device that joined
        if (netRole_ == NetRole::Host && id == kBack) return actionOf(Action::Kind::NetLeave);
        if (id >= kPlayerItem && id < kPlayerItem + 7) {
            const int p = id - kPlayerItem;
            const MapEntry& m = maps_[static_cast<std::size_t>(selectedMap_)];
            // The human player stays; a player the map has no headquarters for cannot play.
            if (p != 0 && m.hasPlayer[static_cast<std::size_t>(p)]) inGame_[static_cast<std::size_t>(p)] = !inGame_[static_cast<std::size_t>(p)];
            return std::nullopt;
        }
        if (id >= kLeaderItem && id < kLeaderItem + 7) {
            auto& l = leaders_[static_cast<std::size_t>(id - kLeaderItem)];
            l = (l + 1) % 12;
            return std::nullopt;
        }
        // (The second player's mode: the game's split screen; the port plays it by the computer.)
        if (id >= kModeItem && id < kModeItem + 7) return std::nullopt;
        switch (id) {
            case kScenario:
                if (maps_.empty()) return std::nullopt;
                // The game opens it on the new maps.
                mapWindow_ = true, mapBefore_ = selectedMap_, saveBefore_ = savePick_, mapGroup_ = 1, mapTop_ = 0;
                return std::nullopt;
            case kAlliances: alliances_ = (alliances_ + 1) % 3; return std::nullopt;
            case kObjective: objective_ = (objective_ + 1) % 3; return std::nullopt;
            case kStock: stockLevel_ = (stockLevel_ + 1) % 3; return std::nullopt;
            case kExploration: exploration_ = !exploration_; return std::nullopt;
            case kStartPos: inOrder_ = !inOrder_; return std::nullopt;
            case kBack: screen_ = Screen::Main; return std::nullopt;
            case kStart: {
                if (maps_.empty()) return std::nullopt;
                Action a = actionOf(Action::Kind::FreeGame);
                a.map = maps_[static_cast<std::size_t>(selectedMap_)].path;
                a.players = inGame_;
                a.objective = objective_;
                a.leaders = leaders_;
                a.alliances = alliances_;
                a.startGoods = stockLevel_ == 0 ? 1 : 2 * stockLevel_;
                a.exploration = exploration_;
                a.randomStart = !inOrder_;
                a.network = netRole_ == NetRole::Host;
                if (a.network && savePick_ >= 0) a.savedGame = saves_[static_cast<std::size_t>(savePick_)].path;
                return a;
            }
            default: return std::nullopt;
        }
    }
    return std::nullopt;
}

// The world campaign's continents (the game's table): the three it borders
// (opened by conquering it), the map and where it is on the world map.
struct Continent {
    std::array<int, 3> neighbours;
    const char* map;
    int x, y;    // a point inside it on WORLD.LBM: the marker of the chosen one (IO iobob_03)
    int cx, cy;  // where a conquered one has its castle (IO iobob_04)
};
constexpr std::array<Continent, StartScreens::kContinents> kContinentTable = {{
    {{1, 4, 6}, "EUROPE.WLD", 242, 96, 262, 94},
    {{0, 7, -1}, "AFRICA.WLD", 243, 187, 223, 158},
    {{4, 3, -1}, "NAMERICA.WLD", 63, 80, 55, 67},
    {{2, -1, -1}, "SAMERICA.WLD", 119, 190, 120, 202},
    {{2, 0, -1}, "GREEN.WLD", 164, 47, 174, 25},
    {{7, 8, -1}, "AUSTRA.WLD", 429, 262, 460, 262},
    {{0, 8, 7}, "NASIA.WLD", 366, 79, 403, 80},
    {{1, 6, 5}, "SASIA.WLD", 361, 142, 395, 142},
    {{6, 5, -1}, "JAPAN.WLD", 467, 149, 482, 125},
}};

std::string StartScreens::continentMap(int k) { return std::string("DATA/MAPS2/") + kContinentTable[static_cast<std::size_t>(k % kContinents)].map; }

// Europe is always open; the others once a continent they border is conquered.
bool StartScreens::open(int k) const {
    if (k == 0 || conquered_[static_cast<std::size_t>(k)]) return true;
    for (int i = 0; i < kContinents; ++i)
        if (i != k && conquered_[static_cast<std::size_t>(i)])
            for (int n : kContinentTable[static_cast<std::size_t>(i)].neighbours)
                if (n == k) return true;
    return false;
}

void StartScreens::loadWorld() {
    worldLoaded_ = true;
    try {
        IffImage img = parseIff(vfs_.read("GFX/PICS/WORLD.LBM"));
        IffImage mask = parseIff(vfs_.read("GFX/PICS/WORLDMSK.LBM"));
        if (!img.palette || mask.width != img.width || mask.height != img.height) return;
        worldW_ = img.width, worldH_ = img.height;
        worldPixels_ = img.pixels, worldMask_ = mask.pixels, worldPalette_ = *img.palette;
        for (int k = 0; k < kContinents; ++k) {
            const Continent& c = kContinentTable[static_cast<std::size_t>(k)];
            maskValue_[static_cast<std::size_t>(k)] = worldMask_[static_cast<std::size_t>(c.y * worldW_ + c.x)];
        }
        for (int i = 0; i < 256; ++i) remap_[static_cast<std::size_t>(i)] = static_cast<u8>(i);
        if (auto r = vfs_.tryRead("DATA/REMAP.DAT"); r && r->size() >= 260)
            for (int i = 0; i < 256; ++i) remap_[static_cast<std::size_t>(i)] = (*r)[static_cast<std::size_t>(4 + i)];
    } catch (...) {
        worldW_ = 0;
    }
}

// The picture: continents not open yet darkened (REMAP.DAT), the chosen one
// lighter, the conquered ones tinted in the player's blue.
void StartScreens::buildWorld() {
    worldDirty_ = false;
    if (worldW_ == 0) return;
    std::array<int, 256> continentOf{};
    continentOf.fill(-1);
    for (int k = 0; k < kContinents; ++k) continentOf[static_cast<std::size_t>(maskValue_[static_cast<std::size_t>(k)] & 0xFF)] = k;
    Bytes rgba(static_cast<std::size_t>(worldW_ * worldH_) * 4);
    for (std::size_t i = 0; i < worldPixels_.size(); ++i) {
        const int k = continentOf[worldMask_[i]];
        u8 c = worldPixels_[i];
        if (k >= 0 && !open(k)) c = remap_[c];
        const bool sea = worldPixels_[i] == worldPixels_[0];  // the picture's key colour, as at its corner
        // Darkening may land on the key colour: a dark pixel then, not the key's red.
        Rgb col = !sea && c == worldPixels_[0] ? Rgb{16, 16, 16} : worldPalette_.colors[c];
        // The sea shows what is behind it.
        rgba[4 * i] = col.r, rgba[4 * i + 1] = col.g, rgba[4 * i + 2] = col.b, rgba[4 * i + 3] = sea ? 0 : 255;
    }
    if (worldTex_) SDL_DestroyTexture(worldTex_);
    worldTex_ = createRgbaTexture(renderer_, worldW_, worldH_, rgba);
    if (worldTex_) SDL_SetTextureBlendMode(worldTex_, SDL_BLENDMODE_BLEND);
}

// The world map at ((640 - w) / 2, 30) of the background picture, as the game places it.
SDL_FRect StartScreens::worldRect(float sw, float sh) const {
    return onPicture({(640 - static_cast<float>(worldW_)) / 2, 30, static_cast<float>(worldW_), static_cast<float>(worldH_)}, sw, sh);
}

int StartScreens::continentAt(float x, float y, float sw, float sh) const {
    const SDL_FRect r = worldRect(sw, sh);
    if (r.w <= 0 || r.h <= 0) return -1;
    const int px = static_cast<int>((x - r.x) * static_cast<float>(worldW_) / r.w), py = static_cast<int>((y - r.y) * static_cast<float>(worldH_) / r.h);
    if (worldW_ == 0 || px < 0 || py < 0 || px >= worldW_ || py >= worldH_) return -1;
    const u8 m = worldMask_[static_cast<std::size_t>(py * worldW_ + px)];
    for (int k = 0; k < kContinents; ++k)
        if (maskValue_[static_cast<std::size_t>(k)] == m && m != 0) return k;
    return -1;
}

SDL_Texture* StartScreens::picture(int number) {
    if (auto it = pictures_.find(number); it != pictures_.end()) return it->second;
    SDL_Texture* tex = nullptr;
    char path[48];
    if (number >= 2000) {
        // The world campaign's continents: GFX/PICS/MISSION/<the map's name>.LBM.
        std::string map = continentMap(number - 2000);
        map = map.substr(map.rfind('/') + 1);
        std::snprintf(path, sizeof path, "GFX/PICS/MISSION/%s.LBM", map.substr(0, map.find('.')).c_str());
    } else std::snprintf(path, sizeof path, "GFX/PICS/SETUP%03d.LBM", number);
    try {
        IffImage img = parseIff(vfs_.read(path));
        if (img.palette) {
            Bytes rgba(static_cast<std::size_t>(img.width * img.height) * 4);
            for (std::size_t i = 0; i < img.pixels.size(); ++i) {
                const Rgb& c = img.palette->colors[img.pixels[i]];
                rgba[4 * i] = c.r, rgba[4 * i + 1] = c.g, rgba[4 * i + 2] = c.b, rgba[4 * i + 3] = 255;
            }
            tex = createRgbaTexture(renderer_, img.width, img.height, rgba);
            palettes_[number] = *img.palette;
        }
    } catch (...) {
    }
    pictures_[number] = tex;
    return tex;
}

// A rectangle of the 640×480 picture, on the screen (the picture fills the
// window keeping its 4:3).
SDL_FRect StartScreens::onPicture(SDL_FRect r, float sw, float sh) {
    const float k = std::min(sw / 640.0f, sh / 480.0f), ox = (sw - 640 * k) / 2, oy = (sh - 480 * k) / 2;
    return {ox + r.x * k, oy + r.y * k, r.w * k, r.h * k};
}

std::vector<StartScreens::Button> StartScreens::layout(float sw, float sh) const {
    std::vector<Button> b;
    switch (screen_) {
        case Screen::None:
        case Screen::Title:
        case Screen::ChapterEnd:
        case Screen::Loading:
        case Screen::Credits: break;
        case Screen::Main: {
            // The game's main menu, in its order: the two campaigns, resume, load,
            // unlimited play, the introduction, the credits, quit.
            // On the picture, where the game has them: 200×20 from (60, 140), 30 apart.
            const std::array<std::pair<int, int>, 9> items = {{{341, kCampaign}, {573, kWorld}, {342, kContinue}, {343, kLoad}, {344, kFreeGame},
                                                               {389, kOptions}, {345, kIntro}, {346, kCredits}, {347, kQuit}}};
            float y = 140;
            for (auto [text, id] : items) {
                Button bt{onPicture({60, y, 200, 20}, sw, sh), text, {}, id};
                if (id == kContinue) bt.enabled = canContinue_;
                b.push_back(bt);
                y += 30;
                if (id == kFreeGame) {
                    // The port's: network play, after unlimited play (the rest one place lower).
                    b.push_back({onPicture({60, y, 200, 20}, sw, sh), -1, portText(PortText::NetworkGame, polish_), kNetwork});
                    y += 30;
                }
            }
            break;
        }
        case Screen::Options:
            // The game's options (390): the resolution in the game (391) at (170, 150)
            // and back (393) at (220, 440).
            b.push_back({onPicture({170, 150, 300, 20}, sw, sh), 391, {}, kResolution});
            b.push_back({onPicture({220, 440, 200, 20}, sw, sh), 393, {}, kBack});
            break;
        case Screen::Campaign:
            // The game's campaign screen: the chapter's name at (170, 130), choose
            // another (395) at (220, 150), play it (396) at (220, 260), back (397).
            b.push_back({onPicture({220, 150, 200, 20}, sw, sh), 395, {}, kChooseChapter});
            b.push_back({onPicture({220, 260, 200, 20}, sw, sh), 396, {}, kPlayChapter});
            b.push_back({onPicture({220, 440, 200, 20}, sw, sh), 397, {}, kBack});
            break;
        case Screen::Chapters:
            // The chapter selection: the ten 300 x 20 from (170, 125), 25 apart (the
            // closed ones disabled), back (399).
            for (int i = 0; i < 10; ++i) {
                Button bt{onPicture({170, 125 + 25.0f * static_cast<float>(i), 300, 20}, sw, sh), 400 + i, {}, kChapter + i};
                bt.enabled = chapters_[static_cast<std::size_t>(i)];
                b.push_back(bt);
            }
            b.push_back({onPicture({220, 440, 200, 20}, sw, sh), 399, {}, kChaptersBack});
            break;
        case Screen::World: {
            // The game's: start (574) at (240, 380) and back (354) at (240, 410), 160 x 20.
            Button start{onPicture({240, 380, 160, 20}, sw, sh), 574, {}, kWorldStart};
            start.enabled = continent_ >= 0;
            b.push_back(start);
            b.push_back({onPicture({240, 410, 160, 20}, sw, sh), 354, {}, kBack});
            break;
        }
        case Screen::FreeGame: break;  // drawFreeGame
        case Screen::Network: break;   // drawNetwork
    }
    return b;
}

void StartScreens::draw(Ui& ui, const TextArchive* texts, const TextArchive* names, float sw, float sh) {
    if (screen_ == Screen::None) return;
    polish_ = polishEdition(names);
    // The picture: the title, the menu, the campaign's gate, the map choice.
    int pic = 10;
    switch (screen_) {
        case Screen::Title: pic = 998; break;
        case Screen::Campaign:
        case Screen::Chapters: pic = 896; break;
        case Screen::FreeGame: pic = 15; break;
        case Screen::Credits: pic = -1; break;  // none: black, as the game's credits are
        case Screen::Options: pic = 10; break;
        case Screen::Loading: pic = loadingPicture_; break;
        case Screen::World: pic = 990; break;  // the green background
        case Screen::ChapterEnd: pic = chapterDone_ == kWorldWon ? 666 : chapterDone_ == kContinentWon ? 667 : chapterDone_ >= 9 ? 895 : 896; break;
        default: break;
    }
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    if (SDL_Texture* t = picture(pic)) {
        // Fill the window, keeping the picture's 4:3.
        const float s = ui.scale(), w = sw * s, h = sh * s;
        const float k = std::min(w / 640.0f, h / 480.0f);
        SDL_FRect dst{(w - 640 * k) / 2, (h - 480 * k) / 2, 640 * k, 480 * k};
        SDL_RenderTexture(renderer_, t, nullptr, &dst);
    }
    if (screen_ == Screen::Loading && !loadingTitle_.empty()) {
        // The map's title centred 50 above the picture's bottom in font14, as the game writes it.
        const float k = std::min(sw / 640.0f, sh / 480.0f), ox = (sw - 640 * k) / 2 / k, oy = (sh - 480 * k) / 2 / k;
        const float old = ui.scale();
        ui.setScale(old * k);  // in the picture's pixels
        ui.text(ox + (640 - ui.textWidth(loadingTitle_, Ui::FontSize::Large)) / 2, oy + 480 - 50, loadingTitle_, Ui::FontSize::Large);
        ui.setScale(old);
    }
    if (screen_ == Screen::Title || screen_ == Screen::Loading) return;
    if (screen_ == Screen::ChapterEnd) {
        // ONGAME.ENG 422 "completed chapter %d", centred in (40, 420) 560 x 40 of the picture
        // (none after the last chapter).
        // (The world campaign: 581 a continent ruled, 582 the world conquered.)
        const bool world = chapterDone_ >= kContinentWon;
        if (chapterDone_ >= 9 && !world) return;
        std::string t = gameText(texts, world ? (chapterDone_ == kWorldWon ? 582 : 581) : 422);
        if (auto at = t.find("%d"); at != std::string::npos && !world) t.replace(at, 2, std::to_string(chapterDone_ + 1));
        // In the picture's pixels: the UI scaled as the picture is.
        const float k = std::min(sw / 640.0f, sh / 480.0f), ox = (sw - 640 * k) / 2 / k, oy = (sh - 480 * k) / 2 / k;
        const float old = ui.scale();
        ui.setScale(old * k);
        ui.text(ox + 40 + (560 - ui.textWidth(t, Ui::FontSize::Large)) / 2, oy + 420 + (40 - 14) / 2, t, Ui::FontSize::Large);
        ui.setScale(old);
        return;
    }
    if (screen_ == Screen::Credits) {
        // One page: the person's photo (the first pages), then the lines.
        float y = 40;
        if (creditPage_ >= 1 && creditPage_ - 1 < static_cast<int>(creditPictures_.size())) {
            const Palette* pal = creditPalette_ ? &*creditPalette_ : nullptr;
            const SDL_FPoint size = ui.pictureSize(creditPictures_, creditPage_ - 1, pal);
            ui.picture(creditPictures_, creditPage_ - 1, (sw - size.x) / 2, y, pal);
            y += size.y + 16;
        }
        if (creditPage_ < static_cast<int>(creditPages_.size()))
            for (const std::string& line : creditPages_[static_cast<std::size_t>(creditPage_)]) {
                if (!line.empty()) ui.text((sw - ui.textWidth(line, Ui::FontSize::Large)) / 2, y, line, Ui::FontSize::Large);
                y += 16;
            }
        return;
    }
    if (screen_ == Screen::World) {
        if (!worldLoaded_) loadWorld();
        if (worldDirty_) buildWorld();
        if (worldTex_) {
            const SDL_FRect r = worldRect(sw, sh);
            const float s = ui.scale();
            const SDL_FRect dst{r.x * s, r.y * s, r.w * s, r.h * s};
            SDL_RenderTexture(renderer_, worldTex_, nullptr, &dst);
            // A castle (IO iobob_04) on each conquered continent, the marker
            // (iobob_03) on the chosen one, in the picture's pixels.
            const float k = r.w / static_cast<float>(worldW_), old = ui.scale();
            ui.setScale(old * k);
            const float ox = r.x / k, oy = r.y / k;
            for (int c = 0; c < kContinents; ++c)
                if (conquered_[static_cast<std::size_t>(c)]) {
                    const Continent& t = kContinentTable[static_cast<std::size_t>(c)];
                    ui.ioSprite(232, ox + static_cast<float>(t.cx), oy + static_cast<float>(t.cy));
                }
            if (continent_ >= 0) {
                const Continent& t = kContinentTable[static_cast<std::size_t>(continent_)];
                ui.ioSprite(231, ox + static_cast<float>(t.x), oy + static_cast<float>(t.y));
            }
            ui.setScale(old);
        }
    }
    if (screen_ == Screen::FreeGame) {
        drawFreeGame(ui, texts, names, sw, sh);
        return;
    }
    if (screen_ == Screen::Network) {
        drawNetwork(ui, texts, sw, sh);
        return;
    }
    const int titles[] = {0, 340, 394, 348, 0, 0, 0, 390, 0, 398, 0};  // (the world campaign has none)
    const int titleText = titles[static_cast<int>(screen_) - 1];
    std::string title = gameText(texts, titleText);
    if (screen_ == Screen::Main) {
        // Over the buttons, and the copyright line (355) at the foot, as the game has them.
        const SDL_FRect t = onPicture({57, 56, 200, 16}, sw, sh), c = onPicture({21, 462, 300, 14}, sw, sh);
        ui.text(t.x + (t.w - ui.textWidth(title, Ui::FontSize::Large)) / 2, t.y, title, Ui::FontSize::Large);
        ui.text(c.x, c.y, gameText(texts, 355), Ui::FontSize::Large);
    } else if (screen_ == Screen::Campaign || screen_ == Screen::Chapters) {
        // On the picture at (170, 40) 300 wide; the campaign screen also names its chapter at (170, 130).
        const SDL_FRect t = onPicture({170, 40, 300, 20}, sw, sh);
        ui.text(t.x + (t.w - ui.textWidth(title, Ui::FontSize::Large)) / 2, t.y, title, Ui::FontSize::Large);
        if (screen_ == Screen::Campaign && chapter_ >= 0) {
            const std::string c = gameText(texts, 400 + chapter_);
            const SDL_FRect r = onPicture({170, 130, 300, 20}, sw, sh);
            ui.text(r.x + (r.w - ui.textWidth(c, Ui::FontSize::Large)) / 2, r.y, c, Ui::FontSize::Large);
        }
    } else if (titleText > 0) {
        ui.text((sw - ui.textWidth(title, Ui::FontSize::Large)) / 2, 16, title, Ui::FontSize::Large);
    }
    if (screen_ == Screen::Options) {
        // The resolution (212..215, the nearest of the game's four to the window's width) at (170, 120).
        const float w = sw * ui.scale();
        const int res = w < 800 ? 0 : w < 1024 ? 1 : w < 1280 ? 2 : 3;
        const std::string t = gameText(texts, 212 + res);
        const SDL_FRect r = onPicture({170, 120, 300, 20}, sw, sh);
        ui.text(r.x + (r.w - ui.textWidth(t)) / 2, r.y + 4, t);
    }
    for (const Button& bt : layout(sw, sh)) {
        // The game's smaller buttons (under 20 pixels of its picture) take the small font.
        const bool small = bt.r.h < 19.5f * std::min(sw / 640.0f, sh / 480.0f);
        const bool isMap = bt.id >= kMapItem || (bt.id >= kMapGroup && bt.id < kMapGroup + 3);
        const bool green = isMap || (bt.id >= kPlayerItem && bt.id < kLeaderItem + 7) ? bt.selected : bt.enabled;
        // Quitting and going back are red, as in the game.
        const bool red = bt.id == kQuit || bt.id == kBack || bt.id == kChaptersBack || bt.id == kWorldStart;
        ui.button(bt.r, red ? kBackRed : green ? kBackGreen : kBackStone, bt.selected, false, isPressed(bt.id));
        std::string label = bt.text >= 0 ? gameText(texts, bt.text) : bt.label;
        if (bt.id >= kPlayerItem && bt.id < kPlayerItem + 7) {
            const int p = bt.id - kPlayerItem;
            label = withNumber(gameText(texts, 349), p + 1);
        }
        if (bt.id >= kLeaderItem && bt.id < kLeaderItem + 7) label = gameText(names, 250 + leaders_[static_cast<std::size_t>(bt.id - kLeaderItem)]);
        if (bt.id == kObjective) label = gameText(texts, 384) + ": " + gameText(texts, 385 + objective_);
        // The main menu's buttons too take the game's normal font (font11: their style's).
        const auto fs = small || bt.id == kObjective ? Ui::FontSize::Small : Ui::FontSize::Normal;
        if (bt.icon >= 0) {
            ui.ioIcon(bt.icon, bt.r);
            continue;
        }
        const float ty = small ? 2 : 5;
        ui.text(bt.r.x + (bt.r.w - ui.textWidth(label, fs)) / 2, bt.r.y + ty, label, fs, bt.enabled ? Ui::kTextYellow : 0x4C);
    }
}

std::optional<StartScreens::Action> StartScreens::click(float x, float y, float sw, float sh) {
    if (screen_ == Screen::Title || screen_ == Screen::ChapterEnd) {
        screen_ = Screen::Main;
        return std::nullopt;
    }
    if (screen_ == Screen::Loading) {
        screen_ = Screen::None;  // on to the game
        return std::nullopt;
    }
    if (screen_ == Screen::Credits) {
        if (++creditPage_ >= static_cast<int>(creditPages_.size())) screen_ = Screen::Main;
        return std::nullopt;
    }
    if (screen_ == Screen::FreeGame || screen_ == Screen::Network) {
        // In the picture's pixels.
        const float k = std::min(sw / 640.0f, sh / 480.0f);
        const float px = (x - (sw - 640 * k) / 2) / k, py = (y - (sh - 480 * k) / 2) / k;
        return screen_ == Screen::Network ? clickNetwork(px, py) : clickFreeGame(px, py);
    }
    if (screen_ == Screen::World) {
        // A continent on the map: chosen when it is open.
        if (const int k = continentAt(x, y, sw, sh); k >= 0) {
            if (open(k)) continent_ = k, worldDirty_ = true;
            return std::nullopt;
        }
    }
    for (const Button& bt : layout(sw, sh)) {
        if (!hit(bt.r, x, y) || !bt.enabled) continue;
        switch (bt.id) {
            case kCampaign: screen_ = Screen::Campaign; return std::nullopt;
            case kContinue: return actionOf(Action::Kind::Continue);
            case kLoad: return actionOf(Action::Kind::Load);
            case kFreeGame: show(Screen::FreeGame); return std::nullopt;
            case kNetwork: show(Screen::Network); return std::nullopt;
            case kCredits: show(Screen::Credits); return std::nullopt;
            case kOptions: screen_ = Screen::Options; return std::nullopt;
            case kResolution: return actionOf(Action::Kind::Fullscreen);
            case kIntro: return actionOf(Action::Kind::Intro);
            case kQuit: return actionOf(Action::Kind::Quit);
            case kBack: screen_ = Screen::Main; return std::nullopt;
            case kChooseChapter: screen_ = Screen::Chapters; return std::nullopt;
            case kChaptersBack: screen_ = Screen::Campaign; return std::nullopt;
            case kPlayChapter: {
                if (chapter_ < 0) return std::nullopt;
                Action a = actionOf(Action::Kind::Campaign);
                a.mission = chapter_;
                return a;
            }
            case kObjective: objective_ = (objective_ + 1) % 3; return std::nullopt;
            case kWorld:
                show(Screen::World);
                return std::nullopt;
            case kWorldStart: {
                if (continent_ < 0) return std::nullopt;
                Action a = actionOf(Action::Kind::World);
                a.mission = continent_;
                a.map = continentMap(continent_);
                return a;
            }
            case kMapPrev: mapPage_ = std::max(0, mapPage_ - 1); return std::nullopt;
            case kMapNext: ++mapPage_; return std::nullopt;
            case kStart: {
                if (maps_.empty()) return std::nullopt;
                Action a = actionOf(Action::Kind::FreeGame);
                a.map = maps_[static_cast<std::size_t>(selectedMap_)].path;
                a.players = inGame_;
                a.objective = objective_;
                a.leaders = leaders_;
                return a;
            }
            default: break;
        }
        if (bt.id >= kChapter && bt.id < kChapter + 10) {
            chapter_ = bt.id - kChapter;  // chosen: back to the campaign screen
            screen_ = Screen::Campaign;
            return std::nullopt;
        }
        if (bt.id >= kMapGroup && bt.id < kMapGroup + 3) {
            mapGroup_ = bt.id - kMapGroup, mapPage_ = 0;
            if (auto shown = mapsShown(); !shown.empty()) pickMap(shown.front());
            return std::nullopt;
        }
        if (bt.id >= kPlayerItem && bt.id < kPlayerItem + 7) {
            auto& v = inGame_[static_cast<std::size_t>(bt.id - kPlayerItem)];
            v = !v;
            return std::nullopt;
        }
        if (bt.id >= kLeaderItem && bt.id < kLeaderItem + 7) {
            auto& l = leaders_[static_cast<std::size_t>(bt.id - kLeaderItem)];
            l = (l + 1) % 12;
            return std::nullopt;
        }
        if (bt.id >= kMapItem && bt.id < kMapItem + static_cast<int>(maps_.size())) {
            pickMap(bt.id - kMapItem);
            return std::nullopt;
        }
    }
    return std::nullopt;
}

namespace {
// The network screen, in the picture's 640 x 480 pixels: this device's
// addresses (40, 52), host a game (220, 76), the games found from (120, 140)
// 24 apart (eight at most), joining by address (the field at (230, 356),
// join at (440, 356)), a status line (40, 392) and back (220, 440).
constexpr int kNetRows = 8;
SDL_FRect netGameRow(int i) { return {120, 140 + 24.0f * static_cast<float>(i), 400, 20}; }
constexpr SDL_FRect kNetHostButton{220, 76, 200, 20}, kNetField{230, 356, 200, 20}, kNetJoinButton{440, 356, 100, 20}, kNetBackButton{220, 440, 200, 20};
}  // namespace

void StartScreens::drawNetwork(Ui& ui, const TextArchive* texts, float sw, float sh) {
    const float k = std::min(sw / 640.0f, sh / 480.0f), ox = (sw - 640 * k) / 2 / k, oy = (sh - 480 * k) / 2 / k;
    const float old = ui.scale();
    ui.setScale(old * k);
    auto at = [&](SDL_FRect r) { return SDL_FRect{ox + r.x, oy + r.y, r.w, r.h}; };
    auto centred = [&](SDL_FRect r, const std::string& t, Ui::FontSize f = Ui::FontSize::Normal) {
        const SDL_FRect a = at(r);
        ui.text(a.x + (a.w - ui.textWidth(t, f)) / 2, a.y + (a.h - (f == Ui::FontSize::Large ? 14.0f : 11.0f)) / 2, t, f);
    };
    auto left = [&](float x, float y, const std::string& t) { ui.text(ox + x, oy + y, t); };
    centred({70, 20, 500, 20}, portText(PortText::NetworkGame, polish_), Ui::FontSize::Large);
    std::string mine;
    for (const std::string& a : netAddresses_) mine += (mine.empty() ? "" : ", ") + a;
    left(40, 52, portText(PortText::ThisDevice, polish_) + " " + mine);
    ui.button(at(kNetHostButton), kBackGreen, false, false, isPressed(kNetHost));
    centred(kNetHostButton, portText(PortText::HostGame, polish_));
    left(40, 122, portText(PortText::GamesFound, polish_));
    if (netGames_.empty()) left(120, 144, portText(PortText::Searching, polish_));
    for (int i = 0; i < kNetRows && i < static_cast<int>(netGames_.size()); ++i) {
        const net::FoundGame& g = netGames_[static_cast<std::size_t>(i)];
        ui.button(at(netGameRow(i)), kBackStone, false, false, isPressed(kNetGame + i));
        centred(netGameRow(i), utf8ToGameText(g.name) + "  (" + g.address + ")");
    }
    left(40, 360, portText(PortText::JoinAddress, polish_));
    ui.button(at(kNetField), kBackStone, typing_, false, isPressed(kNetAddress));
    {
        const SDL_FRect f = at(kNetField);
        ui.text(f.x + 6, f.y + 4, address_ + (typing_ && (SDL_GetTicks() / 500) % 2 ? "_" : ""));
    }
    ui.button(at(kNetJoinButton), kBackGreen, false, false, isPressed(kNetJoin));
    centred(kNetJoinButton, portText(PortText::Join, polish_));
    if (!netStatus_.empty()) left(40, 392, netStatus_);
    ui.button(at(kNetBackButton), kBackRed, false, false, isPressed(kNetBack));
    centred(kNetBackButton, gameText(texts, 354));
    ui.setScale(old);
}

std::optional<StartScreens::Action> StartScreens::clickNetwork(float x, float y) {
    typing_ = false;
    if (hit(kNetHostButton, x, y)) return actionOf(Action::Kind::NetHost);
    for (int i = 0; i < kNetRows && i < static_cast<int>(netGames_.size()); ++i)
        if (hit(netGameRow(i), x, y)) {
            Action a = actionOf(Action::Kind::NetJoin);
            a.address = netGames_[static_cast<std::size_t>(i)].address;
            a.port = netGames_[static_cast<std::size_t>(i)].port;
            return a;
        }
    if (hit(kNetField, x, y)) {
        typing_ = true;
        return std::nullopt;
    }
    if (hit(kNetJoinButton, x, y)) return joinTyped();
    if (hit(kNetBackButton, x, y)) show(Screen::Main);
    return std::nullopt;
}

std::optional<StartScreens::Action> StartScreens::joinTyped() {
    if (address_.empty()) return std::nullopt;
    Action a = actionOf(Action::Kind::NetJoin);
    a.address = address_;
    // "address:port" (an IPv6 address has more than one colon: no port then).
    if (auto c = address_.rfind(':'); c != std::string::npos && address_.find(':') == c) {
        a.address = address_.substr(0, c);
        a.port = static_cast<u16>(std::atoi(address_.c_str() + c + 1));
    }
    typing_ = false;
    return a;
}

void StartScreens::typeText(const std::string& utf8) {
    if (!typing()) return;
    for (char c : utf8)
        if (address_.size() < 60 && (std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == ':' || c == '-')) address_ += c;
}

std::optional<StartScreens::Action> StartScreens::typeKey(SDL_Keycode k) {
    if (!typing()) return std::nullopt;
    if (k == SDLK_BACKSPACE && !address_.empty()) address_.pop_back();
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) return joinTyped();
    if (k == SDLK_ESCAPE) typing_ = false;
    return std::nullopt;
}

int StartScreens::itemAt(float x, float y, float sw, float sh) const {
    switch (screen_) {
        case Screen::None: return kNothing;
        case Screen::Title:
        case Screen::ChapterEnd:
        case Screen::Loading:
        case Screen::Credits: return kAnywhere;
        default: break;
    }
    if (screen_ == Screen::FreeGame || screen_ == Screen::Network) {
        const float k = std::min(sw / 640.0f, sh / 480.0f);
        const float px = (x - (sw - 640 * k) / 2) / k, py = (y - (sh - 480 * k) / 2) / k;
        if (screen_ == Screen::FreeGame) {
            for (const Item& it : freeGameItems())
                if (hit(it.r, px, py)) return it.id;
            return kNothing;
        }
        if (hit(kNetHostButton, px, py)) return kNetHost;
        for (int i = 0; i < kNetRows && i < static_cast<int>(netGames_.size()); ++i)
            if (hit(netGameRow(i), px, py)) return kNetGame + i;
        if (hit(kNetField, px, py)) return kNetAddress;
        if (hit(kNetJoinButton, px, py)) return kNetJoin;
        if (hit(kNetBackButton, px, py)) return kNetBack;
        return kNothing;
    }
    if (screen_ == Screen::World)
        if (const int c = continentAt(x, y, sw, sh); c >= 0) return 10000 + c;
    for (const Button& bt : layout(sw, sh))
        if (bt.enabled && hit(bt.r, x, y)) return bt.id;
    return kNothing;
}

void StartScreens::press(float x, float y, float sw, float sh) {
    pressed_ = itemAt(x, y, sw, sh);
    pressedIn_ = pressed_ != kNothing;
}

void StartScreens::drag(float x, float y, float sw, float sh) {
    if (pressed_ != kNothing) pressedIn_ = pressed_ == kAnywhere || itemAt(x, y, sw, sh) == pressed_;
}

bool StartScreens::release(float x, float y, float sw, float sh) {
    const bool same = pressed_ != kNothing && (pressed_ == kAnywhere || itemAt(x, y, sw, sh) == pressed_);
    pressed_ = kNothing, pressedIn_ = false;
    return same;
}

}  // namespace s2
