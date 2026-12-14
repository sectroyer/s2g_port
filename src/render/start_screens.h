// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/fs.h"
#include "formats/archive.h"
#include "formats/text.h"
#include "net/session.h"
#include "render/ui.h"

#include <SDL3/SDL.h>

#include <array>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace s2 {

class Vfs;

// The screens before a game: the title, the main menu, the campaign's
// chapters and the unlimited play setup, on the game's pictures
// (GFX/PICS/SETUP*.LBM) with its texts (ONGAME.ENG 340..409).
class StartScreens {
public:
    enum class Screen { None, Title, Main, Campaign, FreeGame, Credits, World, ChapterEnd, Options, Loading, Chapters, Network };
    struct Action {
        // Network play: NetHost (set up a game for others), NetJoin (`address`),
        // NetLeave (out of the network setup), NetLeader (a joined device's `leader`).
        enum class Kind { Campaign, Continue, Load, FreeGame, Quit, Intro, World, Fullscreen, NetHost, NetJoin, NetLeave, NetLeader };
        Kind kind = Kind::Quit;
        int mission = 0;                 // Campaign: the chapter; World: the continent
        std::string map;                 // FreeGame: the map file
        std::array<bool, 7> players{};   // FreeGame: which of the map's players take part
        int objective = 0;               // FreeGame: 0 none, 1 three quarters of the land, 2 total domination
        std::array<int, 7> leaders{};    // FreeGame: each player's leader (0..11: three per nation)
        int alliances = 0;               // FreeGame: 0 each for himself, 1 humans against computers, 2 by nation
        int startGoods = 2;              // FreeGame: the headquarters' stock factor (small 1, normal 2, large 4)
        bool exploration = true;         // FreeGame: fog of war
        bool randomStart = false;        // FreeGame: the start positions shuffled
        bool network = false;            // FreeGame: the host starts its network game
        std::string address;             // NetJoin: the host ("address" or "address:port")
        u16 port = 0;                    // NetJoin: 0 for the usual
        int leader = 0;                  // NetLeader
        std::string savedGame;           // FreeGame (network): the saved game the host continues
    };

    StartScreens(SDL_Renderer* renderer, const Vfs& vfs);
    // Where the editor saves maps: listed with the own maps (WORLDS).
    void setOwnWorlds(fs::path dir) { ownWorlds_ = std::move(dir); }
    ~StartScreens();
    StartScreens(const StartScreens&) = delete;
    StartScreens& operator=(const StartScreens&) = delete;

    void show(Screen s);
    Screen screen() const { return screen_; }
    // A campaign chapter (0..9) completed: the gate (the last one's own
    // picture) with "you have completed chapter n"; any key or click goes
    // on to the main menu.
    // Unlimited play with its map choice open (for screenshots).
    void showMapChoice() {
        show(Screen::FreeGame);
        if (!maps_.empty()) mapWindow_ = true, mapBefore_ = selectedMap_, mapGroup_ = 1, mapTop_ = 0;
    }
    // A game being set up: the game's loading picture for the landscape (0
    // greenland: one of five, 1 wasteland, 2 winter: one of two), or in the
    // world campaign the continent's own; `pick` chooses among them.
    void showLoading(int landscape, int continent, unsigned pick, std::string title = {}) {
        loadingTitle_ = std::move(title);
        loadingPicture_ = continent >= 0 ? 2000 + continent
                          : landscape == 1 ? 804
                          : landscape == 2 ? (pick & 1 ? 811 : 810)
                                           : std::array<int, 5>{801, 802, 803, 805, 806}[pick % 5];
        show(Screen::Loading);
    }
    void showChapterEnd(int chapter) { chapterDone_ = chapter, show(Screen::ChapterEnd); }
    // A continent of the world campaign won: its picture (SETUP667, the world SETUP666)
    // with 581 "you rule this continent" (582 "you have conquered the world").
    void showContinentWon(bool world) { chapterDone_ = world ? kWorldWon : kContinentWon, show(Screen::ChapterEnd); }
    static constexpr int kContinentWon = 100, kWorldWon = 101;
    // Which of the ten campaign chapters are open.
    void setChapters(const std::array<bool, 10>& open) {
        chapters_ = open;
        if (chapter_ < 0 || !open[static_cast<std::size_t>(chapter_)])
            for (int i = 0; i < 10; ++i)
                if (open[static_cast<std::size_t>(i)]) chapter_ = i;  // the last one open
    }
    // The chapter the campaign screen offers (the last one played).
    void setChapter(int c) { if (c >= 0 && c < 10) chapter_ = c; }
    // The world campaign: which of the nine continents are conquered.
    static constexpr int kContinents = 9;
    void setWorld(const std::array<bool, kContinents>& conquered) { conquered_ = conquered, worldDirty_ = true; }
    // The continent's map (DATA/MAPS2/...).
    static std::string continentMap(int k);
    // Whether a game is running that "continue" goes back to.
    void setCanContinue(bool c) { canContinue_ = c; }
    // The options screen's resolution line: whether the game runs in full screen.
    void setFullscreen(bool f) { fullscreen_ = f; }

    // Network play. The setup screen serves the host (every player in game
    // may be a computer or a network player; devices that joined show with
    // their names) and the joined devices (the host's setup, shown; only
    // their own leader can be chosen).
    enum class NetRole { None, Host, Guest };
    void setNetRole(NetRole r) { netRole_ = r, typing_ = false; }
    NetRole netRole() const { return netRole_; }
    // The network screen: the games found, this device's addresses, a status line (game letters).
    void setNetGames(std::vector<net::FoundGame> games, std::vector<std::string> addresses) {
        netGames_ = std::move(games), netAddresses_ = std::move(addresses);
    }
    void setNetStatus(std::string s) { netStatus_ = std::move(s); }
    // The setup as the host has it: a joined device shows it, the host takes
    // the names and leaders of the devices that joined.
    void setNetLobby(const net::Lobby& l, int mySlot);
    // The host: its setup into the lobby (kinds, leaders, the map, the options).
    void fillLobby(net::Lobby& l, const std::string& hostName) const;
    // The host may continue a saved game (the map choice's fourth tab):
    // the saves (path, the slot's title, the map's path), the one chosen,
    // and who plays in it (the app reads the save: players in game, those
    // played by people, who start as network players).
    struct SavedGame {
        std::string path, title, map;
    };
    void setSavedGames(std::vector<SavedGame> s) { saves_ = std::move(s), savePick_ = -1; }
    std::optional<std::string> chosenSave() const {
        return savePick_ >= 0 && savePick_ < static_cast<int>(saves_.size()) ? std::optional(saves_[static_cast<std::size_t>(savePick_)].path) : std::nullopt;
    }
    void setSavedPlayers(const std::array<bool, 7>& inGame, const std::array<bool, 7>& people);
    // Typing the host's address on the network screen.
    bool typing() const { return typing_ && screen_ == Screen::Network; }
    void typeText(const std::string& utf8);
    std::optional<Action> typeKey(SDL_Keycode k);

    // Screen size in UI pixels.
    // `texts`: ONGAME.ENG; `names`: NAMES.ENG (the leaders, 250..261).
    void draw(Ui& ui, const TextArchive* texts, const TextArchive* names, float sw, float sh);
    std::optional<Action> click(float x, float y, float sw, float sh);
    // A button acts when it is let go of, not when pressed: press() marks
    // the button under the finger or mouse (drawn pressed while the pointer
    // stays on it), drag() follows the pointer, release() says whether it
    // was let go of on the same button (then click() at that point).
    void press(float x, float y, float sw, float sh);
    void drag(float x, float y, float sw, float sh);
    bool release(float x, float y, float sw, float sh);

private:
    struct MapEntry {
        std::string path, title, author;
        int width = 0, height = 0, players = 0;
        std::array<bool, 7> hasPlayer{};
        std::array<int, 7> nation{};
        int group = 0;  // 0 the game's old maps, 1 the new ones, 2 the own (made with the editor)
    };
    struct Button {
        SDL_FRect r;
        int text;    // ONGAME.ENG index, or -1 with `label`
        std::string label;
        int id;
        bool enabled = true;
        bool selected = false;
        int icon = -1;  // an IO.DAT picture instead of a text
    };
    std::vector<Button> layout(float sw, float sh) const;
    static SDL_FRect onPicture(SDL_FRect r, float sw, float sh);
    void loadMaps();
    SDL_Texture* picture(int number);

    SDL_Renderer* renderer_;
    const Vfs& vfs_;
    Screen screen_ = Screen::None;
    std::array<bool, 10> chapters_{};
    bool canContinue_ = false, fullscreen_ = false;
    int chapterDone_ = 0;
    int chapter_ = -1;
    int loadingPicture_ = 801;
    std::string loadingTitle_;  // the map's title, written on the loading picture  // 2000 + n: the world campaign's continent n
    std::vector<MapEntry> maps_;
    fs::path ownWorlds_;
    int selectedMap_ = 0;
    int mapGroup_ = 0, mapPage_ = 0;  // the tab of the map list and its page
    std::vector<int> mapsShown() const;  // the maps of the tab
    std::array<bool, 7> inGame_{};
    std::array<int, 7> leaders_{};
    void pickMap(int i);
    int objective_ = 0;
    // Unlimited play's setup as the game has it (screen 2 on SETUP015), in
    // the picture's 640 x 480 pixels: per player in game, leader and mode
    // (0 human, 2 computer); scenario, alliances, goal, wares, exploration,
    // start position; the map choice window over it.
    std::array<int, 7> modes_{};
    int alliances_ = 0, stockLevel_ = 1;
    bool exploration_ = true, inOrder_ = true;
    bool mapWindow_ = false;
    int mapTop_ = 0, mapBefore_ = 0;
    struct Item {
        SDL_FRect r;
        int id;
    };
    std::vector<Item> freeGameItems() const;
    // Network play.
    NetRole netRole_ = NetRole::None;
    std::array<bool, 7> netSlots_{};       // host: the player is played on another device
    std::array<std::string, 7> netNames_;  // the setup's names (game letters), empty for computers
    std::array<u8, 7> netKinds_{};         // the setup's kinds (net::Slot::Kind)
    int netMe_ = -1;                        // a joined device's slot
    std::string netTitle_;                  // a joined device: the map's title
    int netPlayers_ = 0;                    // a joined device: the map's players
    std::vector<net::FoundGame> netGames_;
    std::vector<std::string> netAddresses_;
    std::string netStatus_, address_;
    bool typing_ = false;
    bool polish_ = false;
    // The button being pressed (see press()): kAnywhere on screens a click anywhere goes on from.
    static constexpr int kNothing = -1, kAnywhere = -2;
    int pressed_ = kNothing;
    bool pressedIn_ = false;
    int itemAt(float x, float y, float sw, float sh) const;
    bool isPressed(int id) const { return pressed_ == id && pressedIn_; }
    std::vector<SavedGame> saves_;
    int savePick_ = -1, saveBefore_ = -1;
    std::string modeLabel(int p, const TextArchive* names) const;
    void drawNetwork(Ui& ui, const TextArchive* texts, float sw, float sh);
    std::optional<Action> clickNetwork(float x, float y);
    std::optional<Action> joinTyped();
    void drawFreeGame(Ui& ui, const TextArchive* texts, const TextArchive* names, float sw, float sh);
    std::optional<Action> clickFreeGame(float x, float y);
    std::unordered_map<int, SDL_Texture*> pictures_;
    std::unordered_map<int, Palette> palettes_;  // each picture's own
    // The world campaign's map (GFX/PICS/WORLD.LBM), its continents
    // (WORLDMSK.LBM), the darkening of those not open yet (DATA/REMAP.DAT).
    void loadWorld();
    void buildWorld();
    bool open(int continent) const;
    int continentAt(float x, float y, float sw, float sh) const;
    SDL_FRect worldRect(float sw, float sh) const;
    std::array<bool, kContinents> conquered_{};
    int continent_ = -1;
    bool worldLoaded_ = false, worldDirty_ = true;
    int worldW_ = 0, worldH_ = 0;
    std::vector<u8> worldPixels_, worldMask_;
    Palette worldPalette_{};
    std::array<u8, 256> remap_{};
    std::array<int, kContinents> maskValue_{};
    SDL_Texture* worldTex_ = nullptr;
    // The credits: text pages (DATA/TXT2/CREDITnn.ENG) and photos (DATA/CREDITS.LST).
    void loadCredits();
    std::vector<std::vector<std::string>> creditPages_;
    ItemArchive creditPictures_;
    std::optional<Palette> creditPalette_;  // GFX/PALETTE/PAL5.BBM
    int creditPage_ = 0;
};

}  // namespace s2
