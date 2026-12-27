// SPDX-License-Identifier: GPL-3.0-or-later
// s2g — game entry point.
//
// Uses SDL's callback entry points (SDL_AppInit/Event/Iterate/Quit) so the
// platform owns the main loop; this is what the browser and iOS builds need.
//
// Current state: map viewer.
//   s2g [--game-dir DIR] [--save-game-dir] [--map PATH] [--zoom Z]
//       [--center X,Y] [--screenshot OUT.bmp]
// Controls: drag (any mouse button / touch) to scroll, wheel or +/- to zoom,
// arrow keys to scroll, M toggles the minimap (click it to jump), Esc quits
// (when no road is being laid out).
// Click a free node of your land for the action window (flag or building), a
// flag or building for its window (build a road, remove, demolish, attack). Click a flag to start a road, then
// click nodes to lay it out segment by segment; clicking a flag (or the
// current end again) builds it. Backspace takes back the last segment, right
// click or Esc cancels the road. B toggles build mode (building-quality icons;
// [ and ] choose the building, shown in the title; a click places it).
// Alt+click on an enemy military building or headquarters attacks it with up
// to 10 soldiers. The other players are played by the computer (--computer:
// player 1 too, to watch). F5 saves the game, F9 loads it again. C (or
// --campaign) opens the campaign: the missions open so far.

#define SDL_MAIN_USE_CALLBACKS 1
#include "core/exe_tables.h"
#include "core/config.h"
#include "core/text_encoding.h"
#include "core/vfs.h"
#include "formats/bob.h"
#include "formats/map.h"
#include "formats/original_save.h"
#include "formats/text.h"
#include "render/map_view.h"
#include "render/minimap.h"
#include "platform/audio_session.h"
#include "platform/share.h"
#include "sim/build_quality.h"
#include "sim/game.h"
#include "sim/road_plan.h"
#include "sim/ai.h"
#include "render/action_window.h"
#include "render/info_window.h"
#include "render/menu_bar.h"
#include "render/message_window.h"
#include "render/campaign_window.h"
#include "render/settings_window.h"
#include "render/statistics_window.h"
#include "render/observation_window.h"
#include "world/terrain.h"
#include "render/overview_windows.h"
#include "render/start_screens.h"
#include "render/port_texts.h"
#include "net/session.h"
#include "core/exe_tables.h"
#include "build_id.h"
#include "render/editor_screen.h"
#include "render/intro_player.h"
#include "formats/rtx.h"
#include "render/sound.h"
#include "formats/anim.h"
#include "platform/app_icon.h"
#include "platform/music.h"
#include "audio/cd_music.h"
#include "formats/cd_image.h"
#include "formats/xmidi.h"
#include "render/ui.h"

#include <random>
#include <set>
#include <atomic>
#include <thread>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cmath>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <sstream>
#include <string>

namespace fs = s2::fs;

namespace {

constexpr const char* kDefaultMap = "DATA/MAPS2/EUROPE.WLD";
constexpr int kDefaultWindowW = 1280;
constexpr int kDefaultWindowH = 800;
constexpr float kKeyScrollPx = 24.0f;
constexpr float kZoomStep = 1.25f;
// The map window (M, the menu bar's map), in UI units: a game window with
// the map and the four buttons of the game's (land, buildings, roads, zoom:
// io067..io069 and io090: IO.DAT 85..87, 108).
// On touch screens a second row of the port's own buttons stands in for keys
// (pause, acceleration, the headquarters, back): kTouchRow higher.
constexpr float kTouchRow = 40;
SDL_FRect mapWindowFrame(float uw, float uh, float aspect, bool touch) {
    const float w = std::min(360.0f, uw * 0.4f);
    const float mapH = (w - 2 * s2::Ui::kSideWidth - 8) / std::max(0.5f, aspect);
    return {uw - w - 8, 8, w, std::min(uh - 60, mapH + s2::Ui::kTitleHeight + s2::Ui::kBottomHeight + 58 + (touch ? kTouchRow : 0))};
}
SDL_FRect mapWindowInner(SDL_FRect f, bool touch) {
    return {f.x + s2::Ui::kSideWidth + 4, f.y + s2::Ui::kTitleHeight + 4, f.w - 2 * s2::Ui::kSideWidth - 8,
            f.h - s2::Ui::kTitleHeight - s2::Ui::kBottomHeight - 50 - (touch ? kTouchRow : 0)};
}
// The touch row, above the game's buttons: pause (IO.DAT 131, the hourglass),
// acceleration (164, the runner with the stopwatch), headquarters (180) and
// back to the last place (103).
constexpr int kTouchButtons = 4;
constexpr int kTouchIcons[kTouchButtons] = {131, 164, 180, 103};
SDL_FRect mapWindowTouchButton(SDL_FRect f, int i) {
    return {f.x + 19 + 36.0f * static_cast<float>(i), f.y + f.h - 52 - kTouchRow, 36, 36};
}
// The game's buttons: three layers from (19, h - 52), 36 apart, and the
// zoom at the right edge (w - 55), 36 x 36 each.
SDL_FRect mapWindowButton(SDL_FRect f, int i) {
    const float x = i < 3 ? 19 + 36.0f * static_cast<float>(i) : f.w - 55;
    return {f.x + x, f.y + f.h - 52, 36, 36};
}

struct App {
    // Chances of sounds while drawing (not the game's state).
    std::uint32_t drawSeed = 12345;
    std::uint32_t drawRng() { return (drawSeed = drawSeed * 1103515245u + 12345u) >> 16; }
    std::unique_ptr<s2::Vfs> vfs;
    s2::MapFile map;
    s2::LandscapeAssets landscape;
    std::unique_ptr<s2::Game> game;
    s2::StepClock clock;
    std::array<s2::ItemArchive, s2::kNations> nations;
    s2::BobSet jobs;
    s2::BobSet carriers;
    std::optional<s2::RoadPlan> roadPlan;  // a road being laid out
    std::vector<s2::ComputerPlayer> computers;
    s2::UiAssets uiAssets;
    std::unique_ptr<s2::Ui> ui;
    s2::ActionWindow action;
    s2::InfoWindow info;
    s2::MenuBar menu;
    s2::MessageWindow messages;
    s2::CampaignWindow campaign;
    s2::SettingsWindow settings;
    s2::StatisticsWindow stats;
    s2::MainMenuWindow mainMenu;
    s2::OptionsWindow options;
    s2::AttackWindow attackWin;
    s2::ShipListWindow shipList;
    s2::PostWindow post;
    // Reminders to save: the step of the last save, and which were sent.
    std::uint64_t savedAt = 0;
    bool reminded30 = false, reminded60 = false;
    // A short notice at the top of the screen (game text), until the given time.
    std::string notice;
    std::uint64_t noticeUntil = 0;
    s2::GameOverWindow gameOver;
    s2::SaveLoadWindow saveLoad;
    s2::TextFileWindow textFile;       // F8 the keyboard layout, F9 the ReadMe
    s2::HelpLineWindow helpLine;       // I: the tooltip of what the pointer is over, in a window
    s2::ConfirmWindow confirm;         // the game's questions: demolish? end game?
    bool showNames = false, showStatus = false;  // C, S: the houses' names and status on the map
    std::optional<SDL_FPoint> lastPlace;          // B: where the view was before the last jump
    bool overNoted = false;
    bool effectsOn = true, musicOn = true;
    int effectsVolume = 100, musicVolume = 100;
    int autosaveMinutes = 0;           // 0 off
    std::uint64_t lastSwipe = 0;       // time of the last trackpad scroll event (ms)
    // A touch screen: a window's title bar tapped twice closes it (a tap on its close button).
    const void* titleTapped = nullptr;  // the window whose title bar was tapped last
    std::uint64_t titleTapAt = 0;
    float titleTapX = 0, titleTapY = 0;
    std::optional<SDL_FPoint> closeTap;  // where the close button is, for the release
    bool paused = false;               // P: the game stands still
    // The game's speed: each step runs the game `speed` times. V switches
    // between 1 and 2; with the cheat ("winter" typed) Alt+1..6 choose
    // 1, 2, 5, 10, 25, 100.
    int speed = 1;
    bool cheat = false;
    std::string typed;                 // the last letters typed (for the cheat)
    s2::Movable mapMove;               // the map window, moved by its title bar
    int continent = -1;                // the world campaign's continent being played
    std::array<bool, s2::StartScreens::kContinents> conquered{};  // kept in world.dat
    std::uint64_t lastAutosave = 0;    // game step of the last autosave
    bool played = false;               // a game has been played (not just the map behind the menu)
    std::set<std::string> sharedTaken;  // shared saved games taken in (one can arrive twice: at start and as an event)
    bool away = false;                 // the app sent away (its sound let go); SDL hands these events over twice
    s2::InventoryWindow inventory;
    s2::BuildingsWindow buildingList;
    s2::CampaignProgress progress;
    int currentMission = -1;
    bool wonNoted = false;
    s2::TextArchive missionTexts;
    // The music: the game's songs (MIDI) and the CD's tracks (imported into
    // MP3s on a thread of its own, once); `music` is the one that plays.
    std::unique_ptr<s2::MusicPlayer> midi, cd;
    s2::MusicPlayer* music = nullptr;
    std::vector<int> cdTracks;  // the CD's track numbers, as the CD player shows them
    std::thread cdImport;
    std::atomic<bool> cdImported{false};
    bool preferMidi = false;    // --midi-music: the songs even when the CD's music is there
    s2::MusicWindow musicWindow;  // F10 the CD player, F11 the MIDI player
    s2::Animations anims;          // ROM_ANIM.DAT
    s2::ItemArchive workPictures;  // CBOB/ROM_BOBS.LST
    s2::ItemArchive shipSprites;   // BOOT_Z.LST
    std::array<s2::ItemArchive, 6> missionSprites;  // MIS0BOBS.LST .. MIS5BOBS.LST
    s2::ItemArchive soundArchive;  // SOUNDDAT/SOUND.LST
    std::unique_ptr<s2::SoundPlayer> sound;
    int fogPlayer = -1;
    // The player played on this device (0 in a game alone; in a network game
    // the slot the host gave it), and which players are people, not computers.
    int me = 0;
    std::array<bool, 7> humans{true};
    // Network play: the session (hosting or joined), the search for games on
    // the network screen, this device's addresses and name.
    std::unique_ptr<s2::net::Session> net;
    std::unique_ptr<s2::net::Browser> browser;
    std::vector<std::string> addresses;
    std::string netName;
    s2::Bytes lastLobby;               // the host's setup as last published
    std::uint64_t waitingSince = 0;    // SDL ticks the game began waiting for others (0: not waiting)
    bool desyncSaved = false;          // the game saved when the devices' games parted ways
    bool startRelease = false;         // a start screen button let go of: its click goes through
    std::string netSave;               // the host's chosen saved game, as last read
    std::uint64_t netSaveTick = 0;     // its step
    // Network tests (Options::netHost ...).
    int netTestPlayers = 0, netTestTicks = 0;
    std::string netTestMap, netTestShot;
    bool netTestFlags = false;
    std::uint64_t netTestDoneAt = 0;
    std::uint64_t loadingUntil = 0;
    bool continentWon = false;  // the world campaign's continent just won  // the loading picture's end (SDL ticks)
    // Unlimited play's options for the next game set up (see StartScreens::Action).
    struct FreeSetup {
        int alliances = 0, startGoods = 2;
        bool exploration = true, randomStart = false;
        std::uint32_t shuffle = 0;  // the start positions' shuffle (the same on every device of a network game)
    } freeSetup;
    std::uint64_t frame = 0;
    bool buildMode = false;                // B: quality icons shown, clicks place `buildType`
    bool showSites = false;                // the menu bar's house: building sites shown (clicks as usual)
    int buildType = 0;
    s2::TextArchive names;                 // NAMES.ENG (building names: 50 + type)
    s2::TextArchive texts;                 // ONGAME.ENG (window texts)
    std::string baseTitle;
    std::string mapPath;  // the map the game was started on
    bool classicAi = true;  // computer players are the game's own (else the port's)
    std::array<int, 7> leaders = {-1, -1, -1, -1, -1, -1, -1};  // unlimited play: each player's leader
    std::unique_ptr<s2::StartScreens> start;
    std::unique_ptr<s2::IntroPlayer> intro;  // the introduction while it plays
    float pressX = 0, pressY = 0;
    bool pressed = false;
    std::unique_ptr<s2::EditorScreen> editor;  // the map editor, while it is open
    // Touch screens: the interface this much larger than on a desktop (the
    // windows; the menu bar more), and the taps with several fingers that
    // stand in for the keys C and S.
    float touchUi = 1;
    bool touch = false;  // a touch screen (whatever the scale: a phone's is below 1)
    int fingers = 0, tapFingers = 0;  // down now; the most at once in this touch
    Uint64 tapStart = 0;
    float tapMoved = 0;               // how far the fingers moved (screen fractions)
    bool tapPinched = false;
    std::unique_ptr<s2::MapView> view;
    std::unique_ptr<s2::Minimap> minimap;
    bool showMinimap = false;  // the map window: closed at the start, as in the game
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    bool dragging = false;
    // The observation windows (display options; the game has two).
    std::array<s2::ObservationWindow, 2> observes;
    std::array<SDL_Texture*, 2> observeTex{};  // their views, drawn each frame
    int observeDragging = -1;                  // the one whose view is being dragged
    std::optional<std::string> screenshotPath;
};

struct Options {
    std::optional<fs::path> gameDir;
    std::optional<fs::path> documents;  // everything the game keeps goes under this folder
    bool saveGameDir = false;
    std::string map = kDefaultMap;
    std::optional<fs::path> originalSave;  // WORLDNNN.DAT of a game saved by the original game
    float zoom = 0;  // 0 = pick from display density
    std::optional<std::pair<int, int>> center;
    std::optional<std::pair<int, int>> windowSize;  // the window in points (e.g. an iPad's 1024x768)
    std::optional<int> exportSave;                  // a slot (1..10, 11 the autosave) packed for sharing
    std::optional<std::string> importSave;          // a shared saved game into a free slot
    std::optional<std::string> screenshot;
    std::optional<std::string> writeIcon;
    bool touchUi = false;  // the interface as on a touch screen (always so on iOS)
#if defined(S2_EDITOR_APP)
    bool editor = true;    // the editor's own application starts in it
#else
    bool editor = false;   // start in the map editor
#endif  // save the application's icon picture (BMP) and quit
    bool demo = false;
    int demoTicks = 40;
    bool buildMode = false;
    bool computerAll = false;  // player 0 is played by the computer too
    bool openAction = false;   // open the action window next to the headquarters (for screenshots)
    bool openActionFlag = false;  // ... on the headquarters' flag
    int openActionShore = 0;      // ... at the player's first node with water next to it (2: a flag put there)
    bool openInfo = false;     // open a building's window (for screenshots)
    bool campaign = false;     // start with the campaign window
    int campaignStart = -1;    // start mission N the way the campaign window does
    int openSettings = -1;     // open the settings window at page N (for screenshots)
    int openStats = -1;        // open the statistics window at statistic N (for screenshots)
    bool softSynth = false;       // music through the port's own synthesizer (as on Linux)
    bool midiMusic = false;       // the songs even when the CD's music is there
    std::optional<SDL_FPoint> pointer;  // --pointer X,Y
    int world = -1;               // start the world campaign's continent N (0 Europe .. 8 Japan)
    std::string openWindow;    // open a window by name (for screenshots): map, menu, inventory, people, ships, expedition, buildings, productivity, wares
    int openInfoType = s2::kBuildingHeadquarters;
    int openInfoPage = 0;
    bool music = true;
    bool fightDemo = false;  // developer check: a fight on a generated two-player meadow
    bool menu = false;       // start with the title and main menu (also without any options)
    bool classicAi = true;  // the game's own computer player (--simple-ai: the port's)
    std::string freeGame;    // start an unlimited play game on this map, as the setup screen does
    // Network play tests on one computer (not in the usage text): host the --free-game map and start once
    // netHost - 1 devices joined; join a host; stop after netTicks steps (the state hash to stderr, a
    // screenshot to netShot); netFlags: flags near the headquarters now and then, so commands travel.
    int netHost = 0, netTicks = 0;
    std::string netJoin, netShot, netLoad;  // netLoad: the host continues this saved game
    bool netFlags = false;
    bool planRoad = false;   // a road being laid out from the headquarters' flag (for screenshots)
    int showBuilding = -1;   // a finished building of this type next to the headquarters (for screenshots)
    int startScreen = -1;    // show start screen N (1 title .. 4 unlimited play, 5 credits, 6 the world campaign, 7 a chapter's end, 8 unlimited play's map choice, 9 the options, 10 the loading picture, 11 the chapter selection, 12 a continent won; for screenshots)
    std::optional<std::string> load;  // a saved game to start from
    std::optional<std::string> save;  // write the game here once started (after --ticks)
    int mission = -1;                 // play mission N (DATA/MISSIONS/MIS_nnnn.RTX)
};

std::optional<Options> parseArgs(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::optional<std::string> {
            if (i + 1 >= argc) return std::nullopt;
            return std::string(argv[++i]);
        };
        if (a == "--save-game-dir") {
            o.saveGameDir = true;
            continue;
        }
        if (a == "--fight-demo") {
            o.fightDemo = true;
            continue;
        }
        if (a == "--classic-ai") {
            o.classicAi = true;
            continue;
        }
        if (a == "--simple-ai") {
            o.classicAi = false;
            continue;
        }
        if (a == "--plan-road") {
            o.planRoad = true;
            continue;
        }
        if (a == "--editor") {
            o.editor = true;
            continue;
        }
        if (a == "--touch-ui") {
            o.touchUi = true;
            continue;
        }
        if (a == "--menu") {
            o.menu = true;
            continue;
        }
        if (a == "--midi-music") {
            o.midiMusic = true;
            continue;
        }
        if (a == "--no-music") {
            o.music = false;
            continue;
        }
        if (a == "--soft-synth") {
            o.softSynth = true;
            continue;
        }
        if (a == "--campaign") {
            o.campaign = true;
            continue;
        }
        if (a == "--info-page" && i + 1 < argc) {
            o.openInfoPage = std::stoi(argv[++i]);
            continue;
        }
        if (a == "--open-info") {
            o.openInfo = true;
            if (i + 1 < argc && std::isdigit(static_cast<unsigned char>(argv[i + 1][0]))) o.openInfoType = std::stoi(argv[++i]);
            continue;
        }
        if (a == "--open-action") {
            o.openAction = true;
            if (i + 1 < argc && std::string(argv[i + 1]) == "flag") o.openActionFlag = true, ++i;
            else if (i + 1 < argc && std::string(argv[i + 1]) == "shore") o.openActionShore = 1, ++i;
            else if (i + 1 < argc && std::string(argv[i + 1]) == "shore-flag") o.openActionShore = 2, ++i;
            continue;
        }
        if (a == "--computer") {
            o.computerAll = true;
            continue;
        }
        if (a == "--build-mode") {
            o.buildMode = true;
            continue;
        }
        if (a == "--demo") {
            o.demo = true;
            continue;
        }
        if (a == "--net-flags") {
            o.netFlags = true;
            continue;
        }
        auto v = next();
        if (!v) return std::nullopt;
        if (a == "--game-dir") o.gameDir = *v;
        else if (a == "--documents") o.documents = *v;
        else if (a == "--map") o.map = *v;
        else if (a == "--zoom") o.zoom = std::stof(*v);
        else if (a == "--export-save") o.exportSave = std::atoi(v->c_str());
        else if (a == "--import-save") o.importSave = *v;
        else if (a == "--window-size") {
            int w = 0, h = 0;
            if (std::sscanf(v->c_str(), "%dx%d", &w, &h) != 2 || w < 320 || h < 240) return std::nullopt;
            o.windowSize = std::pair{w, h};
        }
        else if (a == "--pointer") {  // the pointer for a screenshot, in UI pixels
            float x = 0, y = 0;
            if (std::sscanf(v->c_str(), "%f,%f", &x, &y) == 2) o.pointer = SDL_FPoint{x, y};
        }
        else if (a == "--screenshot") o.screenshot = *v;
        else if (a == "--write-icon") o.writeIcon = *v;
        else if (a == "--ticks") o.demoTicks = std::stoi(*v);
        else if (a == "--load") o.load = *v;
        else if (a == "--original-save") o.originalSave = fs::path(*v);
        else if (a == "--save") o.save = *v;
        else if (a == "--mission") o.mission = std::stoi(*v);
        else if (a == "--campaign-start") o.campaignStart = std::stoi(*v);
        else if (a == "--open-settings") o.openSettings = std::stoi(*v);
        else if (a == "--open-stats") o.openStats = std::stoi(*v);
        else if (a == "--open") o.openWindow = *v;
        else if (a == "--start-screen") o.startScreen = std::stoi(*v);
        else if (a == "--free-game") o.freeGame = *v;
        else if (a == "--net-host") o.netHost = std::stoi(*v);
        else if (a == "--net-join") o.netJoin = *v;
        else if (a == "--net-ticks") o.netTicks = std::stoi(*v);
        else if (a == "--net-shot") o.netShot = *v;
        else if (a == "--net-load") o.netLoad = *v;
        else if (a == "--world") o.world = std::stoi(*v);
        else if (a == "--show-building") o.showBuilding = std::stoi(*v);
        else if (a == "--center") {
            int x = 0, y = 0;
            if (std::sscanf(v->c_str(), "%d,%d", &x, &y) != 2) return std::nullopt;
            o.center = {x, y};
        } else return std::nullopt;
    }
    return o;
}

SDL_AppResult fail(const char* fmt, const std::string& arg) {
    std::fprintf(stderr, fmt, arg.c_str());
    std::fprintf(stderr, "\n");
    // Started from the Finder there is no terminal: say it in a box too.
    char msg[1024];
    std::snprintf(msg, sizeof msg, fmt, arg.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "S2G_Port", msg, nullptr);
    return SDL_APP_FAILURE;
}

// A Settlers II installation in a documents folder, or up to two folders deep in it.
std::optional<fs::path> findGameIn(const fs::path& docs) {
    std::error_code ec;
    std::vector<fs::path> look{docs};
    for (const auto& e : fs::directory_iterator(docs, ec))
        if (e.is_directory(ec)) {
            look.push_back(e.path());
            for (const auto& e2 : fs::directory_iterator(e.path(), ec))
                if (e2.is_directory(ec)) look.push_back(e2.path());
        }
    for (const fs::path& p : look)
        if (s2::checkGameDir(p).ok) return p;
    return std::nullopt;
}

// No (good) game folder configured: the system's folder dialog asks for it,
// again until a Settlers II installation is chosen or the dialog is cancelled.
std::optional<fs::path> askGameDir(const std::string& why) {
#if defined(SDL_PLATFORM_IOS)
    // iOS has no folder dialog: the game is copied into the app's own files
    // (Finder, the device, Files: S2G_Port), and looked for there, two
    // folders deep.
    (void)why;
    if (const char* home = std::getenv("HOME"); home && !s2::documentsDir())
        if (auto found = findGameIn(fs::path(home) / "Documents")) return found;
    SDL_InitSubSystem(SDL_INIT_VIDEO);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "S2G_Port",
                             "S2G_Port plays The Settlers II\u2122 Gold Edition with your own copy of the game.\n\n"
                             "Connect the iPad to your computer, open it in Finder (or iTunes), choose Files and copy your "
                             "Settlers II folder (the one with DATA and GFX) onto S2G_Port. Then start the app again.",
                             nullptr);
    return std::nullopt;
#else
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) return std::nullopt;
    std::string text = why + "\n\nS2G_Port plays The Settlers II\u2122 Gold Edition with your own copy of the game. Choose the folder of your installation (the one with DATA and GFX).";
    for (;;) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "S2G_Port", text.c_str(), nullptr);
        struct Result {
            bool done = false;
            std::optional<fs::path> dir;
        } result;
        SDL_ShowOpenFolderDialog(
            [](void* user, const char* const* files, int) {
                auto* r = static_cast<Result*>(user);
                if (files && files[0]) r->dir = fs::path(files[0]);
                r->done = true;
            },
            &result, nullptr, nullptr, false);
        while (!result.done) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {}
            SDL_Delay(10);
        }
        if (!result.dir) return std::nullopt;  // cancelled
        s2::GameDirCheck check = s2::checkGameDir(*result.dir);
        if (check.ok) return result.dir;
        text = "That folder is not a The Settlers II\u2122 installation (" + result.dir->string() + ").";
    }
#endif
}

bool saveScreenshot(SDL_Renderer* ren, const std::string& path) {
    SDL_Surface* s = SDL_RenderReadPixels(ren, nullptr);
    if (!s) return false;
    bool ok = SDL_SaveBMP(s, path.c_str());
    SDL_DestroySurface(s);
    return ok;
}

}  // namespace

void updateTitle(struct App& app);
bool loadGameFrom(App& app, const std::string& path);
void fillCampaign(App& app);
void saveWorld(const App& app);
bool startContinent(App& app, int continent);
void loadWorld(App& app);
bool loadMission(App& app, int n);
void endIntro(App& app);
void startIntro(App& app);
void addComputer(App& app, int player);
void saveOptions(const App& app);
void loadOptions(App& app);
void openStartMenu(App& app);
void openEditor(App& app);
bool setupGame(App& app, const std::string& mapPath, const std::vector<s2::RtxCommand>& script, const std::array<bool, 7>* players,
               const s2::Bytes* mapData = nullptr, std::uint32_t seed = 1);
void submitCommand(App& app, s2::Command c);
void togglePause(App& app);
void setSpeed(App& app, int speed);
bool gamePaused(App& app);
void leaveNetwork(App& app);
void netAction(App& app, const s2::StartScreens::Action& a);
bool readSavedPlayers(App& app, const std::string& path, std::array<bool, 7>& inGame, std::array<bool, 7>& people, std::uint64_t& tick);
// A map by its path: in the game folder, or (the editor's) a file of its own.
s2::Bytes readMapFile(const App& app, const std::string& path) {
    const s2::fs::path p(path);
    if (p.is_absolute()) {
        std::ifstream in(p, std::ios::binary);
        if (!in) throw std::runtime_error("cannot read " + path);
        return s2::Bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }
    return app.vfs->read(path);
}
std::string quickSavePath();
std::string userFile(const char* name);
std::string ongameText(const struct App& app, std::size_t i);
s2::fs::path cdMusicDir();
bool loadCdPlayer(App& app);
bool saveGameTo(App& app, const std::string& path);
std::string slotPath(int slot);
std::optional<std::string> packSlot(int slot);
int unpackIntoFreeSlot(const std::string& file);
std::vector<s2::SaveLoadWindow::Slot> saveSlots(const App& app, bool saving);
int autosaveChoice(const App& app);
void showLoading(App& app, bool resume);

SDL_AppResult SDL_AppInit(void** appstate, int argc, char** argv) {
    auto opts = parseArgs(argc, argv);
    if (!opts) {
        std::fprintf(stderr,
                     "usage: s2g [--game-dir DIR] [--save-game-dir] [--documents DIR] [--map PATH] [--zoom Z] [--center X,Y] [--window-size WxH] [--export-save SLOT] [--import-save FILE] "
                     "[--screenshot OUT.bmp] [--write-icon OUT.bmp] [--demo [--ticks N]] [--computer [--ticks N]] [--build-mode] [--no-music] [--midi-music] [--soft-synth] [--fight-demo] [--load SAVE] [--save SAVE] [--mission N] [--campaign] [--open-settings PAGE] [--open-stats N] [--open WINDOW] [--menu] [--simple-ai] [--touch-ui] [--editor]\n");
        return SDL_APP_FAILURE;
    }
    if (opts->documents) {
        std::error_code ec;
        s2::setDocumentsDir(fs::absolute(*opts->documents, ec));
    }
    auto dir = s2::findGameDir(opts->gameDir);
    std::string problem;
    if (!dir) problem = "The game folder is not set yet.";
    else if (!s2::checkGameDir(*dir).ok) problem = "The game folder " + dir->string() + " is not a The Settlers II\u2122 installation.";
    if (!problem.empty()) {
        // Found in the documents folder, or asked for in a dialog (a
        // screenshot run has no one to ask).
        std::optional<fs::path> chosen;
        if (s2::documentsDir()) chosen = findGameIn(*s2::documentsDir());
        if (!chosen && !opts->screenshot && !opts->writeIcon) chosen = askGameDir(problem);
        if (!chosen) {
            if (!dir)
                return fail("The Settlers II\u2122 installation is not configured.\n"
                            "Run with --game-dir <path> [--save-game-dir], set S2_GAME_DIR, or edit %s",
                            s2::configFilePath().string());
            std::string missing;
            for (const auto& m : s2::checkGameDir(*dir).missing) missing += "\n  " + m;
            return fail("Not a The Settlers II\u2122 installation. Missing:%s", missing);
        }
        dir = chosen;
        opts->saveGameDir = true;  // remembered for next time
    }
    if (opts->saveGameDir && !s2::saveGameDir(*dir)) std::fprintf(stderr, "warning: could not save config\n");
    // The game's tables, from its own S2.EXE (kept in a cache after the first time).
    if (std::string error; !s2::loadGameTables(dir->string(), userFile("tables.dat"), &error))
        return fail("Could not import the game's tables from S2.EXE (Settlers II\u2122 Gold 1.51 is needed):\n%s", error);

    auto app = std::make_unique<App>();
    app->classicAi = opts->classicAi;
    app->vfs = std::make_unique<s2::Vfs>(*dir);
    app->screenshotPath = opts->screenshot ? opts->screenshot : opts->writeIcon;
    int continuedMission = -1;  // a chapter of the campaign carried on from the original's save
    try {
        std::vector<s2::RtxCommand> script;
        std::string mapPath = opts->map;
        if (opts->mission >= 0) {
            char path[64];
            std::snprintf(path, sizeof path, "DATA/MISSIONS/MIS_%04d.RTX", opts->mission);
            script = s2::parseRtx(app->vfs->read(path));
            for (const auto& c : script)
                if (c.name == "GLOBAL_SET_MAP") {
                    std::snprintf(path, sizeof path, "DATA/MAPS/MISS%03d.WLD", c.arg(0));
                    mapPath = path;
                } else if (c.name == "LOAD_MISSION_TEXTS") {
                    std::snprintf(path, sizeof path, "DATA/TXT/MISS_%03d.ENG", c.arg(0));
                    if (auto t = app->vfs->tryRead(path)) app->missionTexts = s2::parseTextArchive(*t);
                }
        }
        std::optional<s2::OriginalSave> originalSave;
        if (opts->originalSave) {
            // WORLDNNN.DAT and its CNTRLNNN.DAT and TRANSNNN.DAT next to it.
            auto readFile = [](const fs::path& p) {
                std::ifstream f(p, std::ios::binary);
                if (!f) throw std::runtime_error("cannot read " + p.string());
                return s2::Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            };
            const fs::path w = *opts->originalSave;
            std::string name = w.filename().string();
            auto sibling = [&](const char* kind) {
                std::string n = name;
                n.replace(0, 5, kind);
                return w.parent_path() / n;
            };
            originalSave = s2::parseOriginalSave(readFile(w), readFile(sibling("CNTRL")), readFile(sibling("TRANS")));
            if (fs::exists(sibling("MAILS"))) originalSave->letters = s2::parseOriginalMails(readFile(sibling("MAILS")));
            if (fs::exists(sibling("COMPY"))) originalSave->computers = s2::parseOriginalComputers(readFile(sibling("COMPY")), originalSave->control);
            app->map = s2::mapFileOf(*originalSave);
        } else {
            app->map = s2::parseMap(readMapFile(*app, mapPath));
        }
        if (opts->fightDemo) {
            // A flat meadow with two headquarters, 28 nodes apart.
            s2::MapFile& m = app->map;
            m.width = 64, m.height = 40, m.landscape = 0;
            for (auto& l : m.layers) l.assign(64 * 40, 0);
            for (auto& b : m.layers[s2::MapFile::TerrainRsu]) b = 0x08;
            for (auto& b : m.layers[s2::MapFile::TerrainUsd]) b = 0x08;
            for (auto& b : m.layers[s2::MapFile::Altitude]) b = 10;
            for (auto& b : m.layers[s2::MapFile::Shading]) b = 64;
            m.layers[s2::MapFile::ObjectType][20 * 64 + 16] = 0x80;
            m.layers[s2::MapFile::ObjectType][20 * 64 + 44] = 0x80;
            m.layers[s2::MapFile::ObjectIndex][20 * 64 + 44] = 1;
            m.hqX[0] = 36, m.hqY[0] = 21;
        }
        app->landscape = s2::loadLandscape(*app->vfs, app->map.landscape);
        app->nations = s2::loadNationSprites(*app->vfs, app->map.landscape);
        app->jobs = s2::parseBob(app->vfs->read("DATA/BOBS/JOBS.BOB"));
        app->carriers = s2::parseBob(app->vfs->read("DATA/BOBS/CARRIER.BOB"));
        if (originalSave) {
            app->game = std::make_unique<s2::Game>(*originalSave, 1);
            app->savedAt = app->game->currentTick();  // reminders count from the load, as in the game
            // The player's letters, as they were.
            for (const s2::OriginalLetter& l : originalSave->letters)
                if (l.player == 0 && l.kind >= 0 && l.kind <= 24) {
                    s2::Game::Notice n{0, static_cast<s2::Game::Notice::Kind>(l.kind), -1, {std::max(0, l.x), std::max(0, l.y)}, l.buildingType};
                    if (l.kind == s2::Game::Notice::GeologistFound) n.ship = static_cast<int>(l.extra & 0xFF);
                    app->post.add(n, l.time);
                }
            for (const auto& hq : app->game->headquarters())
                if (hq.player >= 0 && hq.player < 7) app->map.hqX[static_cast<std::size_t>(hq.player)] = hq.pos.x, app->map.hqY[static_cast<std::size_t>(hq.player)] = hq.pos.y;
            // Saved during a chapter of the campaign: which one (its script has
            // the events still to come), and on with it.
            for (int n = 0; n < 10 && !originalSave->transport.events.records.empty() && continuedMission < 0; ++n) {
                char path[64];
                std::snprintf(path, sizeof path, "DATA/MISSIONS/MIS_%04d.RTX", n);
                auto data = app->vfs->tryRead(path);
                if (!data) continue;
                const auto missionScript = s2::parseRtx(*data);
                if (!app->game->continueMission(missionScript, *originalSave)) continue;
                continuedMission = n;
                for (const auto& c : missionScript)
                    if (c.name == "LOAD_MISSION_TEXTS") {
                        std::snprintf(path, sizeof path, "DATA/TXT/MISS_%03d.ENG", c.arg(0));
                        if (auto t = app->vfs->tryRead(path)) app->missionTexts = s2::parseTextArchive(*t);
                    }
            }
        } else {
            app->game = std::make_unique<s2::Game>(app->map, 1);
        }
        if (!script.empty()) app->game->startMission(script);
        if (auto t = app->vfs->tryRead("DATA/TXT/NAMES.ENG")) app->names = s2::parseTextArchive(*t);
        if (auto t = app->vfs->tryRead("DATA/TXT/ONGAME.ENG")) app->texts = s2::parseTextArchive(*t);
        app->uiAssets = s2::loadUiAssets(*app->vfs);
        if (auto d = app->vfs->tryRead("DATA/ANIMDAT/ROM_ANIM.DAT")) {
            app->anims = s2::parseAnimations(*d);
            app->game->setAnimations(&app->anims);
        }
        if (auto d = app->vfs->tryRead("DATA/CBOB/ROM_BOBS.LST")) app->workPictures = s2::parseLst(*d);
        if (auto d = app->vfs->tryRead("DATA/BOOT_Z.LST")) app->shipSprites = s2::parseLst(*d);
        for (int i = 0; i < 6; ++i)
            if (auto d = app->vfs->tryRead("DATA/MIS" + std::to_string(i) + "BOBS.LST")) app->missionSprites[static_cast<std::size_t>(i)] = s2::parseLst(*d);
        if (auto d = app->vfs->tryRead("DATA/SOUNDDAT/SOUND.LST")) app->soundArchive = s2::parseLst(*d);
    } catch (const std::exception& e) {
        return fail("failed to load map: %s", e.what());
    }

#if defined(SDL_PLATFORM_IOS)
    // The game's sound pauses other apps' (music, videos) instead of mixing with
    // them (the phone's silent switch mutes it, as usual for games).
    SDL_SetHint(SDL_HINT_AUDIO_CATEGORY, "AVAudioSessionCategorySoloAmbient");
#endif
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) return fail("SDL_Init failed: %s", SDL_GetError());
    std::string title = "S2G_Port - " + s2::gameTextToUtf8(app->map.title);
    app->baseTitle = title;
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (app->screenshotPath) flags |= SDL_WINDOW_HIDDEN;
    const int winW = opts->windowSize ? opts->windowSize->first : kDefaultWindowW;
    const int winH = opts->windowSize ? opts->windowSize->second : kDefaultWindowH;
    if (!SDL_CreateWindowAndRenderer(title.c_str(), winW, winH, flags, &app->window,
                                     &app->renderer))
        return fail("window creation failed: %s", SDL_GetError());
    SDL_SetRenderVSync(app->renderer, 1);

    s2::NationSprites ns;
    for (int i = 0; i < s2::kNations; ++i) ns.archives[static_cast<std::size_t>(i)] = &app->nations[static_cast<std::size_t>(i)];
    app->view = std::make_unique<s2::MapView>(app->renderer, app->game->world(), app->landscape, &app->game->network(), ns);
    std::array<int, 7> nations{};
    for (int i = 0; i < 7; ++i) nations[static_cast<std::size_t>(i)] = app->map.nation[static_cast<std::size_t>(i)] & 3;
    app->view->setPlayerNations(nations);
    app->view->setBuildings(&app->game->buildings());
    app->view->setFigures(&app->game->figures(), &app->jobs, &app->carriers, &app->game->wares());
    app->minimap = std::make_unique<s2::Minimap>(app->renderer, app->map, app->landscape);
    app->view->setZoom(opts->zoom > 0 ? opts->zoom : SDL_GetWindowPixelDensity(app->window));
    int cx = app->map.width / 2, cy = app->map.height / 2;
    if (opts->center) cx = opts->center->first, cy = opts->center->second;
    else if (app->map.hqX[0] != 0xFFFF) cx = app->map.hqX[0], cy = app->map.hqY[0];
    if (opts->demo) {
        // A few flags and roads around the view centre, through the command queue.
        using namespace s2::cmd;
        s2::Game& g = *app->game;
        // Roads out of the headquarters' flag (its south-east neighbour).
        s2::NodePos hqFlag = g.world().neighbour({cx, cy}, s2::Dir::SouthEast);
        g.submit(BuildRoad{0, hqFlag, {hqFlag.x - 6, hqFlag.y}});
        g.submit(BuildRoad{0, hqFlag, {hqFlag.x + 5, hqFlag.y + 1}});
        g.submit(BuildRoad{0, {hqFlag.x + 5, hqFlag.y + 1}, {hqFlag.x + 7, hqFlag.y + 6}});
        s2::NodePos site{hqFlag.x + 2, hqFlag.y + 3};
        g.submit(PlaceBuilding{0, site, 0});
        g.submit(BuildRoad{0, hqFlag, g.world().neighbour(site, s2::Dir::SouthEast)});
        // A farm on the nearest spot around the headquarters where one fits.
        g.tick(), g.tick();
        bool farmPlaced = false;
        for (int r = 4; r < 9 && !farmPlaced; ++r)
            for (int dy = -r; dy <= r && !farmPlaced; ++dy)
                for (int dx = -r; dx <= r && !farmPlaced; ++dx) {
                    if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
                    s2::NodePos farm = g.world().wrap(hqFlag.x + dx, hqFlag.y + dy);
                    if (!g.buildingFits(farm, 6) || g.world().owner(farm) != 0) continue;
                    g.submit(PlaceBuilding{0, farm, 6});
                    // Connected to the nearest flag that has a route to it.
                    s2::NodePos farmFlag = g.world().neighbour(farm, s2::Dir::SouthEast);
                    for (s2::NodePos from : {g.world().neighbour(site, s2::Dir::SouthEast), hqFlag})
                        if (s2::findRoadRoute(g.world(), from, farmFlag, s2::RoadType::Normal)) {
                            g.submit(BuildRoad{0, from, farmFlag}, g.currentTick() + 1);
                            break;
                        }
                    farmPlaced = true;
                }
        // A guardhouse near the edge of the land.
        bool guardPlaced = false;
        for (int r = 8; r >= 5 && !guardPlaced; --r)
            for (int dy = -r; dy <= r && !guardPlaced; ++dy)
                for (int dx = -r; dx <= r && !guardPlaced; ++dx) {
                    if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
                    s2::NodePos guard = g.world().wrap(hqFlag.x + dx, hqFlag.y + dy);
                    if (!g.buildingFits(guard, 26) || g.world().owner(guard) != 0) continue;
                    s2::NodePos guardFlag = g.world().neighbour(guard, s2::Dir::SouthEast);
                    if (!s2::findRoadRoute(g.world(), hqFlag, guardFlag, s2::RoadType::Normal)) continue;
                    g.submit(PlaceBuilding{0, guard, 26});
                    g.submit(BuildRoad{0, hqFlag, guardFlag}, g.currentTick() + 1);
                    guardPlaced = true;
                }
        // The first road is busy from the start, so it gets a donkey.
        g.tick();
        for (int i = 0; i < 100; ++i) g.networkForTesting().countUse(0);
        for (int i = 0; i < opts->demoTicks; ++i) g.tick();
        // A road being laid out north of the headquarters (shown, not built).
        app->roadPlan.emplace(g.world(), g.network(), 0, hqFlag);
        app->roadPlan->extendTo({hqFlag.x + 2, hqFlag.y - 4});
        app->roadPlan->extendTo({hqFlag.x + 5, hqFlag.y - 6});
    }
    // Every player but the human one (0) is played by the computer.
    if (opts->mission >= 0) {
        // In a mission, the players the mission names are played by the computer.
        for (int p : app->game->missionComputers())
            if (p != 0) addComputer(*app, p);
        if (opts->computerAll) addComputer(*app, 0);
    } else {
        for (const auto& hq : app->game->headquarters())
            if (hq.player != 0 || opts->computerAll) addComputer(*app, hq.player);
    }
    if (opts->computerAll && !opts->demo)
        for (int i = 0; i < opts->demoTicks; ++i) {
            for (s2::ComputerPlayer& c : app->computers) c.update(*app->game);
            app->game->tick();
        }
    app->ui = std::make_unique<s2::Ui>(app->renderer, app->uiAssets);
    app->ui->setPointer(opts->pointer);
    // The window's (and the Dock's) icon: the Roman headquarters (nation sprite
    // 250 + 5 * gfx); the editor's application its terrain button (EDITIO iocon_348).
    s2::ItemArchive iconArchive;
    int iconIndex = -1;
#if defined(S2_EDITOR_APP)
    if (auto i = app->vfs->tryRead("DATA/IO/EDITIO.IDX"))
        if (auto d = app->vfs->tryRead("DATA/IO/EDITIO.DAT")) {
            iconArchive = s2::parseIdxDat(*i, *d);
            if (auto k = iconArchive.find("iocon_348")) iconIndex = static_cast<int>(*k);
        }
#endif
    const s2::ItemArchive& iconSource = iconIndex >= 0 ? iconArchive : app->nations[0];
    if (iconIndex < 0) iconIndex = 250 + 5 * s2::buildingType(s2::kBuildingHeadquarters).gfx();
    if (SDL_Surface* icon = s2::Ui::createIcon(iconSource, iconIndex, app->landscape.palette, 4)) {
        SDL_SetWindowIcon(app->window, icon);
        SDL_DestroySurface(icon);
    }
    // Only the icon's picture asked for (made into the iPad's icons by tools/ios_icon.sh).
    if (opts->writeIcon) {
        SDL_Surface* big = s2::Ui::createIcon(app->nations[0], 250 + 5 * s2::buildingType(s2::kBuildingHeadquarters).gfx(), app->landscape.palette, 8);
        // iOS shows an icon's transparent parts black: put it on a meadow green.
        SDL_Surface* flat = big ? SDL_CreateSurface(big->w, big->h, SDL_PIXELFORMAT_XRGB8888) : nullptr;
        bool ok = flat && SDL_FillSurfaceRect(flat, nullptr, SDL_MapSurfaceRGB(flat, 0x4a, 0x7a, 0x30)) &&
                  SDL_BlitSurface(big, nullptr, flat, nullptr) && SDL_SaveBMP(flat, opts->writeIcon->c_str());
        if (flat) SDL_DestroySurface(flat);
        if (big) SDL_DestroySurface(big);
        if (!ok) return fail("could not write the icon: %s", SDL_GetError());
        return SDL_APP_SUCCESS;
    }
    // The application's Finder icon, from the same picture, the first time.
    if (!app->screenshotPath)
        if (SDL_Surface* big = s2::Ui::createIcon(iconSource, iconIndex, app->landscape.palette, 8)) {
            if (s2::installAppIcon(big)) std::fprintf(stderr, "application icon set\n");
            SDL_DestroySurface(big);
        }
#if defined(SDL_PLATFORM_IOS)
    opts->touchUi = true;
#endif
    if (opts->touchUi) {
        // Fingers, not a mouse: windows half as large again, the menu bar twice, tooltips above them.
        // On a small screen (a phone: 375 points high) less, so that the game's tallest window
        // (the options, 434 units) still fits above the bar: the scale follows the height,
        // 0.75..1.5, and the bar is a third larger than the windows, at most twice the game's.
        int pointsW = 0, pointsH = 0;
        SDL_GetWindowSize(app->window, &pointsW, &pointsH);
        app->touchUi = std::clamp(static_cast<float>(std::min(pointsW, pointsH)) / 500.0f, 0.75f, 1.5f);
        app->ui->setTouch(true);
        app->touch = true;
        app->menu.setZoom(std::min(2.0f, app->touchUi * 4 / 3) / app->touchUi);
        app->options.setPortRow(false);
        app->saveLoad.setShare(s2::canShareFiles());
    }
    app->ui->setScale(opts->zoom > 0 ? opts->zoom : app->touchUi * SDL_GetWindowPixelDensity(app->window));
    app->ui->setMapArchive(&app->landscape.objects, &app->landscape.palette);
    app->ui->setNationArchives({&app->nations[0], &app->nations[1], &app->nations[2], &app->nations[3]});
    app->ui->setJobFigures(&app->jobs);
    app->shipList.setShipSprites(app->shipSprites.size() ? &app->shipSprites : nullptr);
    app->mapPath = opts->map;
    app->start = std::make_unique<s2::StartScreens>(app->renderer, *app->vfs);
    app->start->setOwnWorlds(s2::fs::path(userFile("worlds")));  // the editor's maps
    if (!opts->computerAll && !opts->demo) {
        app->fogPlayer = 0;  // fog of war for the human player
        app->view->setViewer(0);
    }
    app->view->setWorkAnimations(&app->anims, app->workPictures.size() ? &app->workPictures : nullptr);
    app->view->setShips(&app->game->ships(), app->shipSprites.size() ? &app->shipSprites : nullptr);
    {
        const s2::MissionState& ms = app->game->mission();
        app->view->setMissionHeadquarters(ms.active && ms.hqBobs[0] >= 0 ? ms.bobs : -1, ms.hqBobs);
    }
    app->view->setShots(&app->game->shots());
    {
        std::array<const s2::ItemArchive*, 6> mis{};
        for (std::size_t i = 0; i < mis.size(); ++i) mis[i] = app->missionSprites[i].size() ? &app->missionSprites[i] : nullptr;
        app->view->setMissionSprites(mis);
    }
    app->view->setHarbourSites([g = app->game.get()](s2::NodePos p) { return g->harbourSite(p); });
    if (opts->music && !app->screenshotPath) app->sound = std::make_unique<s2::SoundPlayer>(app->soundArchive);
    if (SDL_Cursor* c = app->ui->createCursor(static_cast<int>(app->ui->scale() + 0.5f))) SDL_SetCursor(c);
    if (opts->openAction) {
        // A free node near the first headquarters.
        s2::NodePos hq{cx, cy};
        // At the pointer, if one is given (else at the top left).
        const float ax = opts->pointer ? opts->pointer->x : 40, ay = opts->pointer ? opts->pointer->y : 40;
        for (const auto& h : app->game->headquarters())
            if (h.player == 0) hq = h.pos;
        if (opts->openActionShore) {
            s2::Game& g = *app->game;
            const s2::World& w = g.world();
            for (int y = 0; y < w.height() && !app->action.isOpen(); ++y)
                for (int x = 0; x < w.width() && !app->action.isOpen(); ++x) {
                    const s2::NodePos n{x, y};
                    if (w.owner(n) != 0 || w.borderNode(n) || !s2::flagAllowed(w, n) || g.network().flagAt(n) || !s2::waterNextTo(w, n)) continue;
                    if (opts->openActionShore == 2) {
                        g.submit(s2::cmd::PlaceFlag{0, n});
                        g.tick();
                        if (!g.network().flagAt(n)) continue;
                    }
                    app->action.open(g, 0, n, ax, ay);
                    app->view->centerScreenOn(static_cast<float>(x), static_cast<float>(y), 1280, 800);
                }
        }
        if (opts->openActionFlag)
            for (const s2::Building& b : app->game->buildings())
                if (b.used && b.player == 0 && b.type == s2::kBuildingHeadquarters && app->game->network().flag(b.flag))
                    app->action.open(*app->game, 0, app->game->network().flag(b.flag)->pos, ax, ay);
        for (int r = 2; r < 8 && !app->action.isOpen(); ++r)
            for (int d = 0; d < 6 && !app->action.isOpen(); ++d) {
                s2::NodePos n = app->game->world().wrap(hq.x + (d % 3 - 1) * r, hq.y + (d / 3 == 0 ? r : -r));
                app->action.open(*app->game, 0, n, ax, ay);
            }
        if (!opts->pointer) app->action.hover(70, 75);  // over the first button: its name in the title
    }
    // Music: the game's songs (DATA/SOUNDDAT/SNG/SNG_0001.DAT ...), one after another.
    if (opts->music && !app->screenshotPath) {
        std::vector<s2::Bytes> songs;
        for (int i = 1; i <= 99; ++i) {
            char path[64];
            std::snprintf(path, sizeof path, "DATA/SOUNDDAT/SNG/SNG_%04d.DAT", i);
            auto d = app->vfs->tryRead(path);
            if (!d) continue;
            try {
                for (auto& smf : s2::xmidiToSmf(*d)) songs.push_back(std::move(smf));
            } catch (const std::exception&) {
            }
        }
        app->midi = opts->softSynth ? s2::createSynthMusicPlayer() : s2::createMusicPlayer();
        app->midi->setSongs(std::move(songs));
        app->music = app->midi.get();
        app->preferMidi = opts->midiMusic;
        // The CD's music, if the game folder has the CD (imported the first time).
        if (loadCdPlayer(*app)) {
            if (!app->preferMidi) app->music = app->cd.get();
        } else if (s2::findCdImage(*dir)) {
            app->cdImport = std::thread([a = app.get(), gameDir = *dir] { a->cdImported = s2::importCdMusic(gameDir, cdMusicDir()); });
        }
        app->music->start();
    }
    if (opts->fightDemo) {
        s2::Game& g = *app->game;
        s2::NodePos guard{36, 20};
        g.submit(s2::cmd::PlaceBuilding{1, guard, 26});
        g.submit(s2::cmd::BuildRoad{1, g.world().neighbour({44, 20}, s2::Dir::SouthEast), g.world().neighbour(guard, s2::Dir::SouthEast)}, 1);
        for (int t = 0; t < 8000 && !(g.buildings().size() > 2 && g.buildings()[2].soldiers[0] == 3); ++t) g.tick();
        g.submit(s2::cmd::Attack{0, guard, 10});
        for (int t = 0; t < opts->demoTicks; ++t) g.tick();
    }
    if (opts->exportSave) {
        auto path = packSlot(*opts->exportSave - 1);
        if (path) std::fprintf(stderr, "shared game: %s\n", path->c_str());
        else std::fprintf(stderr, "slot %d has no game\n", *opts->exportSave);
    }
    // A shared saved game: given by the embedding app, or the file iOS started
    // the app for.
    std::optional<std::string> importFile = opts->importSave;
    if (!importFile)
        if (std::string f = s2::launchedWithFile(); f.size() > 8 && SDL_strcasecmp(f.c_str() + f.size() - 8, ".s2gsave") == 0)
            importFile = f;
    int importedSlot = -1;
    if (importFile) {
        app->sharedTaken.insert(*importFile);
        importedSlot = unpackIntoFreeSlot(*importFile);
        std::fprintf(stderr, importedSlot >= 0 ? "imported into slot %d\n" : "not imported (no free slot or not a saved game)\n", importedSlot + 1);
    }
    if (opts->load && !loadGameFrom(*app, *opts->load)) return fail("could not load %s", opts->load->c_str());
    if (opts->save && !saveGameTo(*app, *opts->save)) return fail("could not save %s", opts->save->c_str());
    app->progress = s2::CampaignProgress::load(userFile("campaign.dat"));
    loadWorld(*app);
    if (!app->screenshotPath) loadOptions(*app);
    if (app->music && !app->musicOn) app->music->stop();
    if (app->music) app->music->setVolume(app->musicVolume);
    if (app->sound) app->sound->setVolume(app->effectsVolume);
    // Started without options, the start menu. The documents folder and a
    // shared saved game to take in don't count: an app embedding the game
    // passes them, and the player still starts at the menu.
    const int plainArgc = 1 + (opts->documents ? 2 : 0) + (opts->importSave ? 2 : 0);
    if (opts->menu || argc == plainArgc) {
        openStartMenu(*app);
        app->start->show(s2::StartScreens::Screen::Title);
        if (importedSlot >= 0) app->saveLoad.open(false, saveSlots(*app, false));  // the shared game, ready to load
        else if (!app->screenshotPath) startIntro(*app);                          // the introduction first
    }
    if (opts->startScreen > 0) {
        openStartMenu(*app);
        if (opts->openWindow == "load") app->saveLoad.open(false, saveSlots(*app, false));
        if (opts->startScreen == 7) app->start->showChapterEnd(3);  // the end of chapter 4
        else if (opts->startScreen == 8) app->start->showMapChoice();
        else if (opts->startScreen == 10) app->start->showLoading(app->map.landscape, -1, 0, app->map.title);
        else if (opts->startScreen == 11) app->start->show(s2::StartScreens::Screen::Chapters);
        else if (opts->startScreen == 12) app->start->show(s2::StartScreens::Screen::Network);
        else if (opts->startScreen == 12) app->start->showContinentWon(false);
        else app->start->show(static_cast<s2::StartScreens::Screen>(opts->startScreen == 9 ? 8 : std::clamp(opts->startScreen, 1, 6)));
    }
    app->currentMission = continuedMission >= 0 ? continuedMission : opts->mission;
    if (opts->campaign) {
        fillCampaign(*app);
        app->campaign.open();
    }
    if (opts->showBuilding >= 0)
        for (const auto& hq : app->game->headquarters())
            if (hq.player == 0) {
                bool placed = false;
                for (int k = 0; k < 15 * 15 && !placed; ++k) {
                    const s2::NodePos p = app->game->world().wrap(hq.pos.x - 7 + k % 15, hq.pos.y - 7 + k / 15);
                    if (app->game->world().owner(p) != 0 || !app->game->buildingFits(p, opts->showBuilding)) continue;
                    placed = true;
                    app->game->submit(s2::cmd::PlaceBuilding{0, p, opts->showBuilding});
                    app->game->tick();
                    s2::Building& b = app->game->buildingForTesting(static_cast<s2::u16>(app->game->buildings().size() - 1));
                    b.finished = true, b.productivity = 100;
                    app->view->centerScreenOn(static_cast<float>(p.x), static_cast<float>(p.y), 1280, 800);
                    break;
                }
            }
    // (After --show-building, so its building can be opened.)
    if (opts->openInfo)
        for (std::size_t i = 0; i < app->game->buildings().size(); ++i)
            if (app->game->buildings()[i].used && app->game->buildings()[i].player == 0 &&
                app->game->buildings()[i].type == opts->openInfoType && !app->info.isOpen())
                app->info.openBuilding(static_cast<s2::u16>(i), 40, 40);
    app->info.setPage(opts->openInfoPage);
    if (opts->planRoad)
        for (const auto& hq : app->game->headquarters())
            if (hq.player == 0) {
                const s2::NodePos flag = app->game->world().neighbour(hq.pos, s2::Dir::SouthEast);
                app->roadPlan.emplace(app->game->world(), app->game->network(), 0, flag);
                app->roadPlan->extendTo(app->game->world().wrap(flag.x - 3, flag.y + 2));
                if (opts->openWindow == "roadend") app->action.openRoadEnd(*app->game, 0, app->roadPlan->end(), 40, 40);
            }
    if (opts->openWindow == "menu") app->mainMenu.open();
    if (opts->openWindow == "observe") app->observes[0].open({static_cast<float>(cx), static_cast<float>(cy)}, 40, 40);
    if (opts->openWindow == "help")
        if (auto d = app->vfs->tryRead("DATA/ONLINE/HELP0000.ENG")) app->textFile.openHelp(ongameText(*app, 183), *d, 280);
    if (opts->openWindow == "helpline") app->helpLine.toggle();
    if (opts->openWindow == "endgame") app->confirm.openEndGame(false);
    if (opts->openWindow == "demolish")
        for (std::size_t i = 0; i < app->game->buildings().size(); ++i)
            if (app->game->buildings()[i].used && app->game->buildings()[i].type != s2::kBuildingHeadquarters) {
                app->confirm.openDemolish(static_cast<s2::u16>(i));
                break;
            }
    if (opts->openWindow == "fast") app->speed = 2, app->cheat = true;
    if (opts->openWindow == "start") app->start->show(s2::StartScreens::Screen::Main);
    if (opts->openWindow == "options") app->options.open();
    if (opts->openWindow == "keys")
        if (auto d = app->vfs->tryRead("DATA/TXT2/KEYS.ENG")) app->textFile.open(ongameText(*app, 182), *d);
    if (opts->openWindow == "cd") {
        if (app->cdTracks.empty()) loadCdPlayer(*app);  // (a screenshot has no music: only the track list)
        app->musicWindow.open(true, app->cdTracks);
    }
    if (opts->openWindow == "midi") app->musicWindow.open(false, {});
    if (opts->openWindow == "labels") app->showNames = app->showStatus = true;
    if (opts->openWindow == "save") app->saveLoad.open(true, saveSlots(*app, true), autosaveChoice(*app));
    if (opts->openWindow == "load") app->saveLoad.open(false, saveSlots(*app, false));
    if (opts->openWindow == "gameover") app->gameOver.open(0);
    if (opts->openWindow == "attack")
        for (const s2::Building& b : app->game->buildings())
            if (b.used && b.player != 0 && !app->action.isOpen() && app->game->attackersAvailable(0, {b.pos[0], b.pos[1]}) > 0)
                app->action.openAttack(*app->game, 0, {b.pos[0], b.pos[1]}, 40, 40);
    if (opts->openWindow == "inventory") app->inventory.open();
    if (opts->openWindow == "people") app->inventory.open(1);
    if (opts->openWindow == "ships") app->shipList.open();
    if (opts->openWindow == "post") app->post.open();
    if (opts->openWindow == "map") app->showMinimap = true;
    if (opts->openWindow == "expedition" || opts->openWindow == "expedition-ready") {
        // A ship with an expedition's cargo next to the headquarters (for screenshots);
        // "-ready" has it wait for orders with two ways and a colony to found.
        for (const auto& h : app->game->headquarters())
            if (h.player == 0 && app->game->ships().empty()) app->game->addShipForTesting(0, {h.pos.x + 3, h.pos.y + 2});
        if (!app->game->ships().empty()) {
            s2::Ship& s = app->game->shipForTesting(0);
            s.mode = s2::Ship::Mode::Expedition;
            s.wares[1] = 4, s.wares[2] = 6, s.people[s2::kJobBuilder] = 1;
            const bool ready = opts->openWindow == "expedition-ready";
            s.sailing = !ready, s.sectors = {false, false, true, true, false, false}, s.canFound = ready;
            app->shipList.openAt(0);
        }
    }
    if (opts->openWindow == "buildings") app->buildingList.open(false);
    if (opts->openWindow == "productivity") app->buildingList.open(true);
    if (opts->openWindow == "wares") app->stats.openWares();
    if (opts->openStats >= 0) {
        app->stats.show(static_cast<s2::Stat>(opts->openStats % s2::kStats), 0);
        app->stats.open();
    }
    if (opts->openSettings >= 0) app->settings.open(static_cast<s2::SettingsWindow::Page>(opts->openSettings % 4));
    app->game->takeSoundEvents();  // nothing from the steps run before the first frame
    app->buildMode = opts->buildMode;
    updateTitle(*app);
    app->view->centerOnNode(cx, cy);
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(app->renderer, &w, &h);
    app->view->scrollBy(-static_cast<float>(w) / 2, -static_cast<float>(h) / 2);

    if (!opts->freeGame.empty()) {
        std::array<bool, 7> all;
        all.fill(true);
        if (!setupGame(*app, opts->freeGame, {}, &all)) return fail("could not start %s", opts->freeGame);
    }
    app->netTestTicks = opts->netTicks, app->netTestShot = opts->netShot, app->netTestFlags = opts->netFlags;
    if (opts->netHost > 1) {
        app->netTestPlayers = std::min(opts->netHost, 7);
        app->netTestMap = opts->freeGame.empty() ? std::string(kDefaultMap) : opts->freeGame;
        s2::StartScreens::Action a;
        a.kind = s2::StartScreens::Action::Kind::NetHost;
        netAction(*app, a);
        if (!app->net) return fail("could not host: %s", app->netTestMap);
        auto& l = app->net->lobby();
        l.map = app->netTestMap, l.mapTitle = "test", l.mapPlayers = 7;
        for (std::size_t p = 0; p < 7; ++p) l.slots[p] = {p == 0 ? s2::net::Slot::Host : p < static_cast<std::size_t>(app->netTestPlayers) ? s2::net::Slot::Open : s2::net::Slot::Out, p == 0 ? app->netName : std::string(), -1};
        if (!opts->netLoad.empty()) {
            // Continuing a saved game: its players (the others than the host's and
            // the joined ones stay computers), its map, its step.
            std::array<bool, 7> inGame{}, people{};
            if (!readSavedPlayers(*app, opts->netLoad, inGame, people, app->netSaveTick)) return fail("could not read %s", opts->netLoad);
            std::size_t size = 0;
            if (void* m = SDL_LoadFile((opts->netLoad + ".map").c_str(), &size)) l.map.assign(static_cast<const char*>(m), size), SDL_free(m);
            l.saved = true;
            app->netSave = opts->netLoad;
            for (std::size_t p = static_cast<std::size_t>(app->netTestPlayers); p < 7; ++p)
                if (inGame[p]) l.slots[p] = {s2::net::Slot::Computer, {}, -1};
        }
        std::fprintf(stderr, "network test: hosting on port %u\n", app->net->port());
    }
    if (!opts->netJoin.empty()) {
        s2::StartScreens::Action a;
        a.kind = s2::StartScreens::Action::Kind::NetJoin;
        a.address = opts->netJoin;
        if (auto c = a.address.rfind(':'); c != std::string::npos) a.port = static_cast<s2::u16>(std::stoi(a.address.substr(c + 1))), a.address.resize(c);
        netAction(*app, a);
    }
    if (opts->world >= 0 && !startContinent(*app, opts->world % s2::StartScreens::kContinents)) return fail("could not start continent %s", std::to_string(opts->world));
    if (opts->campaignStart >= 0 && !loadMission(*app, opts->campaignStart)) return fail("could not start mission %s", std::to_string(opts->campaignStart));
    if (opts->editor) {
        openEditor(*app);
        // --map: a map to edit (in the game folder, or any file).
        if (opts->map != kDefaultMap) {
            const s2::fs::path p(opts->map);
            if (p.is_absolute()) app->editor->load(p);
            else if (auto r = app->vfs->resolve(opts->map)) app->editor->load(*r);
        }
        if (!opts->openWindow.empty()) app->editor->showWindow(opts->openWindow);
    }
    *appstate = app.release();
    return SDL_APP_CONTINUE;
}

// Window title: the map, and in build mode the building that clicks place.
void updateTitle(App& app) {
    std::string title = app.baseTitle;
    if (app.buildMode) {
        std::string name = "building " + std::to_string(app.buildType);
        std::size_t i = static_cast<std::size_t>(50 + app.buildType);
        if (i < app.names.strings.size() && app.names.strings[i]) name = s2::gameTextToUtf8(*app.names.strings[i]);
        title += "  [build: " + name + "]";
    }
    SDL_SetWindowTitle(app.window, title.c_str());
}

// The user's folder: settings, saved games, the tables, the editor's maps. On
// iOS it is Documents/S2G_Port, where the Finder and the Files app reach it
// (and an install script can keep it) - the first time, what an older
// version kept in Library is copied there. With --documents it is
// <documents>/S2G_Port.
std::string userDir() {
    if (const auto& docs = s2::documentsDir()) {
        const s2::fs::path dir = *docs / "S2G_Port";
        std::error_code ec;
        s2::fs::create_directories(dir, ec);
        return dir.string() + "/";
    }
    char* pref = SDL_GetPrefPath("s2g", "s2g");
    std::string dir = pref ? pref : "";
    SDL_free(pref);
#if defined(SDL_PLATFORM_IOS)
    if (const char* home = SDL_getenv("HOME")) {
        const s2::fs::path docs = s2::fs::path(home) / "Documents" / "S2G_Port";
        std::error_code ec;
        if (!s2::fs::exists(docs, ec)) {
            s2::fs::create_directories(docs, ec);
            if (!dir.empty())
                s2::fs::copy(dir, docs, s2::fs::copy_options::recursive | s2::fs::copy_options::skip_existing, ec);
            const s2::fs::path oldConfig = s2::fs::path(home) / "Library/Application Support/s2g_port/config.ini";
            if (s2::fs::exists(oldConfig, ec)) s2::fs::copy_file(oldConfig, docs / "config.ini", s2::fs::copy_options::skip_existing, ec);
        }
        return docs.string() + "/";
    }
#endif
    return dir;
}

std::string userFile(const char* name) { return userDir() + name; }

// Where the CD's music is kept once imported.
s2::fs::path cdMusicDir() { return s2::fs::path(userFile("music")); }

// The CD player with the imported tracks (false if there are none). It
// plays them one after another (the game's "normal CD player").
bool loadCdPlayer(App& app) {
    std::vector<std::string> files;
    app.cdTracks.clear();
    auto tracks = s2::importedCdTracks(cdMusicDir());
    // Or converted beforehand next to the game's files (s2dump ios-folder), for devices without the CD image.
    if (tracks.empty() && app.vfs) tracks = s2::importedCdTracks(app.vfs->root() / "music");
    for (const auto& f : tracks) {
        files.push_back(f.string());
        app.cdTracks.push_back(std::atoi(f.stem().string().c_str() + 5));  // "trackNN"
    }
    if (files.empty()) return false;
    app.cd = s2::createMp3MusicPlayer(std::move(files));
    app.cd->setOrder(s2::MusicPlayer::Order::Next);
    app.cd->setVolume(app.musicVolume);
    return true;
}

// Plays song or track `index` of `player`, which becomes the music.
void playMusic(App& app, s2::MusicPlayer* player, std::size_t index) {
    if (!player) return;
    if (app.music && app.music != player) app.music->stop();
    app.music = player;
    player->setVolume(app.musicVolume);
    if (app.musicOn && !app.intro) player->play(index);
}

// The campaign window: the Roman campaign's missions (0..9), by their maps' titles.
// The game's world campaign: the continent's map with all its players, the
// computers allied against the human player; the last with a headquarters wins.
bool startContinent(App& app, int k) {
    app.leaders.fill(-1);
    std::array<bool, 7> all;
    all.fill(true);
    if (!setupGame(app, s2::StartScreens::continentMap(k), {}, &all)) return false;
    app.game->setObjective(s2::Game::Objective::Headquarters);
    for (int p = 1; p < 7; ++p) app.game->setTeam(p, 1);
    app.continent = k;
    return true;
}

// The world campaign's conquered continents: nine bytes, '0' or '1'.
void saveWorld(const App& app) {
    char buf[s2::StartScreens::kContinents];
    for (std::size_t i = 0; i < app.conquered.size(); ++i) buf[i] = app.conquered[i] ? '1' : '0';
    if (SDL_IOStream* f = SDL_IOFromFile(userFile("world.dat").c_str(), "wb")) {
        SDL_WriteIO(f, buf, sizeof buf);
        SDL_CloseIO(f);
    }
}

void loadWorld(App& app) {
    std::size_t size = 0;
    if (void* d = SDL_LoadFile(userFile("world.dat").c_str(), &size)) {
        for (std::size_t i = 0; i < app.conquered.size() && i < size; ++i) app.conquered[i] = static_cast<const char*>(d)[i] == '1';
        SDL_free(d);
    }
    if (app.start) app.start->setWorld(app.conquered);
}

void fillCampaign(App& app) {
    std::vector<s2::CampaignWindow::Mission> list;
    for (int n = 0; n < 10; ++n) {
        char path[64];
        std::snprintf(path, sizeof path, "DATA/MAPS/MISS%03d.WLD", 200 + n);
        std::string title = "?";
        if (auto d = app.vfs->tryRead(path)) {
            try {
                title = s2::parseMap(*d).title;
            } catch (const std::exception&) {
            }
        }
        list.push_back({n, title, app.progress.open[static_cast<std::size_t>(n)]});
    }
    app.campaign.setMissions(std::move(list));
}

// Starts mission `n` in place of the current game: its map, graphics, script
// and texts, a new view, the computer opponents it names.
// A new game on `mapPath`: the map, its graphics, the game (with a mission
// script if given), a new view and minimap. `players`, if given, says which
// of the map's players take part; the others are left out. Every player but
// player 0 is a computer player (in a mission, those it names).
bool setupGame(App& app, const std::string& mapPath, const std::vector<s2::RtxCommand>& script, const std::array<bool, 7>* players,
               const s2::Bytes* mapData, std::uint32_t seed) {
    app.continent = -1;  // the world campaign sets it again
    app.continentWon = false;
    try {
        app.view.reset();
        app.minimap.reset();
        app.map = s2::parseMap(mapData ? *mapData : readMapFile(app, mapPath));
        // Unlimited play: the leaders' nations (three leaders per nation).
        if (players)
            for (std::size_t p = 0; p < 7; ++p)
                if (app.leaders[p] >= 0) app.map.nation[p] = app.leaders[p] / 3;
        if (players) {
            auto& type = app.map.layers[s2::MapFile::ObjectType];
            auto& idx = app.map.layers[s2::MapFile::ObjectIndex];
            for (std::size_t i = 0; i < type.size(); ++i)
                if (type[i] == 0x80 && idx[i] < 7 && !(*players)[idx[i]]) type[i] = 0, idx[i] = 0;
            if (app.freeSetup.randomStart) {
                // The start positions shuffled: 100 swaps of two of them, as the game does.
                std::vector<std::size_t> at;
                for (std::size_t i = 0; i < type.size(); ++i)
                    if (type[i] == 0x80 && idx[i] < 7) at.push_back(i);
                std::mt19937 rng(app.freeSetup.shuffle);
                for (int n = 0; n < 100 && at.size() > 1; ++n) std::swap(idx[at[rng() % at.size()]], idx[at[rng() % at.size()]]);
            }
        }
        app.landscape = s2::loadLandscape(*app.vfs, app.map.landscape);
        app.nations = s2::loadNationSprites(*app.vfs, app.map.landscape);
        app.game = std::make_unique<s2::Game>(app.map, seed, players ? app.freeSetup.startGoods : s2::Game::kStartGoodsFactor);
        if (players) {
            // Alliances: humans against computers (the people together, the computers together), or by nation.
            const int mode = app.freeSetup.alliances;
            for (int a = 0; a < 7; ++a)
                for (int b = 0; b < 7; ++b) {
                    if (a == b || !(*players)[static_cast<std::size_t>(a)] || !(*players)[static_cast<std::size_t>(b)]) continue;
                    const auto ua = static_cast<std::size_t>(a), ub = static_cast<std::size_t>(b);
                    if ((mode == 1 && !app.humans[ua] && !app.humans[ub]) || (mode == 1 && app.humans[ua] && app.humans[ub]) || (mode == 2 && (app.map.nation[static_cast<std::size_t>(a)] & 3) == (app.map.nation[static_cast<std::size_t>(b)] & 3)))
                        app.game->setAlliance(a, b);
                }
        }
        app.post.clear();
        app.savedAt = 0;
        app.reminded30 = app.reminded60 = false;
        app.game->setAnimations(&app.anims);
        if (!script.empty()) app.game->startMission(script);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "could not start %s: %s\n", mapPath.c_str(), e.what());
        return false;
    }
    app.mapPath = mapPath;
    s2::NationSprites ns;
    for (int i = 0; i < s2::kNations; ++i) ns.archives[static_cast<std::size_t>(i)] = &app.nations[static_cast<std::size_t>(i)];
    float zoom = app.ui->scale() / app.touchUi;  // the map as on a desktop
    app.view = std::make_unique<s2::MapView>(app.renderer, app.game->world(), app.landscape, &app.game->network(), ns);
    std::array<int, 7> nations{};
    for (int i = 0; i < 7; ++i) nations[static_cast<std::size_t>(i)] = app.map.nation[static_cast<std::size_t>(i)] & 3;
    app.view->setPlayerNations(nations);
    app.view->setBuildings(&app.game->buildings());
    app.view->setFigures(&app.game->figures(), &app.jobs, &app.carriers, &app.game->wares());
    app.view->setWorkAnimations(&app.anims, app.workPictures.size() ? &app.workPictures : nullptr);
    app.view->setShips(&app.game->ships(), app.shipSprites.size() ? &app.shipSprites : nullptr);
    {
        const s2::MissionState& ms = app.game->mission();
        app.view->setMissionHeadquarters(ms.active && ms.hqBobs[0] >= 0 ? ms.bobs : -1, ms.hqBobs);
    }
    app.view->setShots(&app.game->shots());
    {
        std::array<const s2::ItemArchive*, 6> mis{};
        for (std::size_t i = 0; i < mis.size(); ++i) mis[i] = app.missionSprites[i].size() ? &app.missionSprites[i] : nullptr;
        app.view->setMissionSprites(mis);
    }
    app.view->setHarbourSites([g = app.game.get()](s2::NodePos p) { return g->harbourSite(p); });
    // Without exploration (unlimited play) the whole land is seen.
    const bool fog = !players || app.freeSetup.exploration;
    app.view->setViewer(fog ? app.me : -1);
    app.view->setZoom(zoom);
    app.fogPlayer = fog ? app.me : -1;
    app.minimap = std::make_unique<s2::Minimap>(app.renderer, app.map, app.landscape);
    app.minimap->applyFog(app.game->world(), app.fogPlayer);
    app.ui->setMapArchive(&app.landscape.objects, &app.landscape.palette);
    app.ui->setNationArchives({&app.nations[0], &app.nations[1], &app.nations[2], &app.nations[3]});
    app.computers.clear();
    if (!script.empty()) {
        for (int p : app.game->missionComputers())
            if (p != app.me) addComputer(app, p);
    } else {
        for (const auto& hq : app.game->headquarters())
            if (!app.humans[static_cast<std::size_t>(hq.player)]) addComputer(app, hq.player);
    }
    app.roadPlan.reset();
    app.action.close();
    app.info.close();
    app.currentMission = -1;
    app.wonNoted = false;
    app.overNoted = false;
    app.gameOver.close();
    app.baseTitle = "S2G_Port - " + s2::gameTextToUtf8(app.map.title);
    updateTitle(app);
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(app.renderer, &w, &h);
    for (const auto& hq : app.game->headquarters())
        if (hq.player == app.me) app.view->centerScreenOn(static_cast<float>(hq.pos.x), static_cast<float>(hq.pos.y), w, h);
    return true;
}

bool loadMission(App& app, int n) {
    app.leaders.fill(-1);
    std::vector<s2::RtxCommand> script;
    std::string mapPath;
    try {
        char path[64];
        std::snprintf(path, sizeof path, "DATA/MISSIONS/MIS_%04d.RTX", n);
        script = s2::parseRtx(app.vfs->read(path));
        app.missionTexts = {};
        for (const auto& c : script)
            if (c.name == "GLOBAL_SET_MAP") {
                std::snprintf(path, sizeof path, "DATA/MAPS/MISS%03d.WLD", c.arg(0));
                mapPath = path;
            } else if (c.name == "LOAD_MISSION_TEXTS") {
                std::snprintf(path, sizeof path, "DATA/TXT/MISS_%03d.ENG", c.arg(0));
                if (auto t = app.vfs->tryRead(path)) app.missionTexts = s2::parseTextArchive(*t);
            }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "could not start mission %d: %s\n", n, e.what());
        return false;
    }
    if (mapPath.empty() || !setupGame(app, mapPath, script, nullptr)) return false;
    app.currentMission = n;
    if (app.start) app.start->setChapter(n);  // the campaign screen offers it next time
    return true;
}

// The options kept between runs: effects, music, full screen ('0'/'1' each),
// then the effects' and the music's volume (a byte 0..100 each) and the
// autosave's minutes (a byte, 0 off).
void saveOptions(const App& app) {
    const char buf[6] = {app.effectsOn ? '1' : '0', app.musicOn ? '1' : '0',
                         (SDL_GetWindowFlags(app.window) & SDL_WINDOW_FULLSCREEN) ? '1' : '0', static_cast<char>(app.effectsVolume),
                         static_cast<char>(app.musicVolume), static_cast<char>(app.autosaveMinutes)};
    if (SDL_IOStream* f = SDL_IOFromFile(userFile("options.dat").c_str(), "wb")) {
        SDL_WriteIO(f, buf, sizeof buf);
        SDL_CloseIO(f);
    }
}

void loadOptions(App& app) {
    std::size_t size = 0;
    void* d = SDL_LoadFile(userFile("options.dat").c_str(), &size);
    if (!d) return;
    const char* c = static_cast<const char*>(d);
    if (size >= 3) {
        app.effectsOn = c[0] == '1';
        app.musicOn = c[1] == '1';
        if (c[2] == '1') SDL_SetWindowFullscreen(app.window, true);
    }
    if (size >= 5) app.effectsVolume = std::clamp<int>(static_cast<unsigned char>(c[3]), 0, 100), app.musicVolume = std::clamp<int>(static_cast<unsigned char>(c[4]), 0, 100);
    if (size >= 6)
        for (int m : s2::OptionsWindow::kAutosave)
            if (m == static_cast<unsigned char>(c[5])) app.autosaveMinutes = m;
    SDL_free(d);
}

// A computer player: the game's own, or the port's simpler one.
void addComputer(App& app, int player) {
    int leader = app.game->missionLeader(player);
    if (leader < 0 && player < 7) leader = app.leaders[static_cast<std::size_t>(player)];
    if (app.classicAi) app.game->startClassicAi(player, s2::leaderDifficulty(leader));
    else app.computers.emplace_back(player);
}

// ---- Network play (PLAN.md M12) ----

s2::net::Lockstep* lockstepOf(App& app) {
    return app.net && app.net->state() == s2::net::Session::State::Started && app.game ? app.net->lockstep() : nullptr;
}

// A command of this device's player: over the network in a network game.
void submitCommand(App& app, s2::Command c) {
    if (s2::net::Lockstep* l = lockstepOf(app)) l->submit(std::move(c));
    else app.game->submit(std::move(c));
}

bool gamePaused(App& app) {
    if (s2::net::Lockstep* l = lockstepOf(app)) return l->paused();
    return app.paused;
}

// Pausing and the speed: in a network game the host's, for everyone.
void togglePause(App& app) {
    if (s2::net::Lockstep* l = lockstepOf(app)) {
        if (!app.net->isHost()) return;
        if (l->paused()) l->resume();
        else l->pause();
        return;
    }
    app.paused = !app.paused;
}

void setSpeed(App& app, int speed) {
    if (s2::net::Lockstep* l = lockstepOf(app)) {
        if (!app.net->isHost()) return;
        l->setSpeed(speed);
    }
    app.speed = speed;
}

void showNotice(App& app, std::string gameLetters) {
    app.notice = std::move(gameLetters);
    app.noticeUntil = SDL_GetTicks() + 6000;
}

// What two devices must share to play together: the port's rules (the build
// id) and the rules read from the game files (S2.EXE's tables, ROM_ANIM.DAT).
s2::net::Identity netIdentity(const App& app) {
    s2::net::Identity id;
    id.build = S2_BUILD_ID;
    std::uint64_t h = 1469598103934665603ull;
    auto add = [&](s2::ByteSpan b) {
        for (s2::u8 c : b) h = (h ^ c) * 1099511628211ull;
    };
    for (int t = 0; t < static_cast<int>(s2::ExeTable::Count); ++t) add(s2::exeTable(static_cast<s2::ExeTable>(t)));
    if (auto d = app.vfs->tryRead("DATA/ANIMDAT/ROM_ANIM.DAT")) add(*d);
    id.rules = h;
    return id;
}

// Out of network play: the session ends; a game running goes on on this
// device alone, the other people's players played by the computer.
void leaveNetwork(App& app) {
    if (!app.net) return;
    const bool started = app.net->state() == s2::net::Session::State::Started;
    app.net.reset();
    app.lastLobby.clear();
    app.waitingSince = 0;
    app.start->setNetRole(s2::StartScreens::NetRole::None);
    if (started && app.game)
        for (int p = 0; p < 7; ++p)
            if (p != app.me && app.humans[static_cast<std::size_t>(p)]) {
                app.humans[static_cast<std::size_t>(p)] = false;
                addComputer(app, p);
            }
}

// A game alone: this device plays player 0.
void playAlone(App& app) {
    leaveNetwork(app);
    app.me = 0;
    app.humans = {true};
}

// The saved games the host may continue (the save slots, the automatic save).
std::vector<s2::StartScreens::SavedGame> netSavedGames() {
    std::vector<s2::StartScreens::SavedGame> v;
    for (int i = 0; i <= 10; ++i) {
        auto file = [&](const char* ext) {
            std::size_t size = 0;
            std::string out;
            if (void* d = SDL_LoadFile((slotPath(i) + ext).c_str(), &size)) out.assign(static_cast<const char*>(d), size), SDL_free(d);
            return out;
        };
        const std::string title = file(".info"), map = file(".map");
        if (!title.empty() && !map.empty() && s2::fs::exists(slotPath(i))) v.push_back({slotPath(i), title, map});
    }
    return v;
}

// A saved game read for the host's setup: who plays in it (anyone with a
// building), who was played by people (no computer player), its step.
bool readSavedPlayers(App& app, const std::string& path, std::array<bool, 7>& inGame, std::array<bool, 7>& people, std::uint64_t& tick) {
    try {
        std::size_t size = 0;
        std::string mapPath;
        if (void* m = SDL_LoadFile((path + ".map").c_str(), &size)) mapPath.assign(static_cast<const char*>(m), size), SDL_free(m);
        void* d = SDL_LoadFile(path.c_str(), &size);
        if (!d) return false;
        const s2::Bytes data(static_cast<const s2::u8*>(d), static_cast<const s2::u8*>(d) + size);
        SDL_free(d);
        s2::Game g(s2::parseMap(readMapFile(app, mapPath)), 1);
        g.load(data);
        inGame = {}, people = {};
        for (const s2::Building& b : g.buildings())
            if (b.used && b.player < 7) inGame[static_cast<std::size_t>(b.player)] = true;
        for (std::size_t p = 0; p < 7; ++p) people[p] = inGame[p] && !g.classicAi(static_cast<int>(p));
        tick = g.currentTick();
        return true;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "could not read %s: %s\n", path.c_str(), e.what());
        return false;
    }
}

// The network game starts on this device: the host's map, seed and setup.
bool startNetworkGame(App& app, const s2::net::StartInfo& info) {
    const s2::net::Lobby& l = info.lobby;
    app.me = info.me;
    app.humans = l.humans();
    std::array<bool, 7> players{};
    for (std::size_t p = 0; p < 7; ++p) {
        players[p] = l.slots[p].kind != s2::net::Slot::Out;
        app.leaders[p] = l.slots[p].leader;
    }
    app.freeSetup = {l.alliances, l.startGoods, l.exploration, l.randomStart, info.shuffle};
    app.classicAi = true;  // the game's own computer players: part of the game, the same everywhere
    app.speed = 1, app.paused = false;
    app.start->setNetRole(s2::StartScreens::NetRole::None);
    if (!info.savedGame.empty()) {
        // A saved game continued from its step: its map, then the game itself;
        // people take over their players, the computer plays the others.
        if (!setupGame(app, l.map, {}, nullptr, &info.mapFile, info.seed)) {
            leaveNetwork(app);
            return false;
        }
        try {
            app.game->load(info.savedGame);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "network game: the saved game: %s\n", e.what());
            leaveNetwork(app);
            return false;
        }
        app.post.clear();
        app.savedAt = app.game->currentTick();
        app.lastAutosave = app.game->currentTick();
        for (int p = 0; p < 7; ++p) {
            if (app.humans[static_cast<std::size_t>(p)]) app.game->stopClassicAi(p);
            else if (players[static_cast<std::size_t>(p)] && !app.game->classicAi(p)) addComputer(app, p);
        }
        for (const auto& hq : app.game->headquarters())
            if (hq.player == app.me) {
                int w = 0, h = 0;
                SDL_GetRenderOutputSize(app.renderer, &w, &h);
                app.view->centerScreenOn(static_cast<float>(hq.pos.x), static_cast<float>(hq.pos.y), w, h);
            }
    } else {
        if (!setupGame(app, l.map, {}, &players, &info.mapFile, info.seed)) {
            leaveNetwork(app);
            return false;
        }
        app.game->setObjective(static_cast<s2::Game::Objective>(l.objective));
    }
    if (app.game->currentTick() != info.startTick) {
        std::fprintf(stderr, "network game: starts at step %llu, the host's at %llu\n", static_cast<unsigned long long>(app.game->currentTick()),
                     static_cast<unsigned long long>(info.startTick));
        leaveNetwork(app);
        return false;
    }
    app.net->lockstep()->onLeft = [&app](int p) {
        // A device went away: its player goes on as a computer player, at the same step everywhere.
        app.humans[static_cast<std::size_t>(p)] = false;
        addComputer(app, p);
    };
    showLoading(app, false);
    return true;
}

// Once a frame: the search for games, the session, the setup screen.
void updateNetwork(App& app) {
    using S = s2::net::Session::State;
    const bool polish = s2::polishEdition(&app.names);
    if (app.start->screen() == s2::StartScreens::Screen::Network && !app.net) {
        if (!app.browser) app.browser = s2::net::browse();
        if (app.addresses.empty() || app.frame % 300 == 0) app.addresses = s2::net::localAddresses();
        app.start->setNetGames(app.browser->poll(), app.addresses);
    } else {
        app.browser.reset();
    }
    if (!app.net) return;
    app.net->poll();
    for (const auto& n : app.net->takeNotices())
        showNotice(app, s2::portText(n.joined ? s2::PortText::PlayerJoined : s2::PortText::PlayerLeft, polish, s2::utf8ToGameText(n.name)));
    switch (app.net->state()) {
        case S::Connecting: app.start->setNetStatus(s2::portText(s2::PortText::Connecting, polish)); break;
        case S::Lobby:
            if (app.net->isHost() && app.netTestPlayers > 0) {
                // A test: the setup made at the start; it starts once everyone joined.
                int joined = 0;
                for (const auto& sl : app.net->lobby().slots) joined += sl.kind == s2::net::Slot::Joined;
                s2::Writer w;
                s2::io(w, app.net->lobby());
                if (w.out != app.lastLobby) app.lastLobby = w.out, app.net->publish();
                if (joined == app.netTestPlayers - 1) {
                    if (!app.netSave.empty()) {
                        std::size_t size = 0;
                        void* d = SDL_LoadFile(app.netSave.c_str(), &size);
                        const s2::Bytes saved(static_cast<const s2::u8*>(d), static_cast<const s2::u8*>(d) + size);
                        SDL_free(d);
                        app.net->start(readMapFile(app, app.net->lobby().map), 12345, 0, saved, app.netSaveTick);
                    } else {
                        app.net->start(readMapFile(app, app.netTestMap), 12345, 0);
                    }
                    if (auto info = app.net->takeStart()) startNetworkGame(app, *info);
                }
            } else if (app.net->isHost()) {
                // A saved game chosen: who plays in it.
                const std::string chosen = app.start->chosenSave().value_or(std::string());
                if (chosen != app.netSave) {
                    app.netSave = chosen;
                    std::array<bool, 7> inGame{}, people{};
                    if (!chosen.empty() && readSavedPlayers(app, chosen, inGame, people, app.netSaveTick)) app.start->setSavedPlayers(inGame, people);
                }
                // The host's setup screen is the setup: published when it changes.
                app.start->fillLobby(app.net->lobby(), app.netName);
                for (int p = 0; p < 7; ++p)
                    if (app.net->lobby().slots[static_cast<std::size_t>(p)].kind != s2::net::Slot::Joined) app.net->kick(p);
                s2::Writer w;
                s2::io(w, app.net->lobby());
                if (w.out != app.lastLobby) app.lastLobby = w.out, app.net->publish();
                app.start->setNetLobby(app.net->lobby(), 0);
            } else {
                if (app.start->netRole() != s2::StartScreens::NetRole::Guest) {
                    app.start->setNetRole(s2::StartScreens::NetRole::Guest);
                    app.start->show(s2::StartScreens::Screen::FreeGame);
                }
                app.start->setNetLobby(app.net->lobby(), app.net->mySlot());
            }
            app.start->setNetStatus({});
            break;
        case S::Started:
            if (auto info = app.net->takeStart()) startNetworkGame(app, *info);
            break;
        case S::Closed: {
            const bool inGame = lockstepOf(app) != nullptr || (app.game && app.start->screen() == s2::StartScreens::Screen::None);
            std::string why = s2::utf8ToGameText(app.net->error());
            if (inGame) showNotice(app, s2::portText(s2::PortText::HostLeft, polish));
            leaveNetwork(app);
            if (!inGame) {
                app.start->setNetStatus(why);
                app.start->show(s2::StartScreens::Screen::Network);
            }
            break;
        }
    }
}

// The start screens' network actions.
void netAction(App& app, const s2::StartScreens::Action& a) {
    using Kind = s2::StartScreens::Action::Kind;
    switch (a.kind) {
        case Kind::NetHost: {
            playAlone(app);
            app.netName = s2::net::deviceName();
            std::string error;
            app.net = s2::net::Session::host(app.netName, netIdentity(app), &error);
            if (!app.net) {
                app.start->setNetStatus(s2::utf8ToGameText(error));
                return;
            }
            app.start->setNetRole(s2::StartScreens::NetRole::Host);
            app.start->setSavedGames(netSavedGames());
            app.netSave.clear();
            app.start->show(s2::StartScreens::Screen::FreeGame);
            break;
        }
        case Kind::NetJoin:
            playAlone(app);
            app.netName = s2::net::deviceName();
            app.net = s2::net::Session::join(a.address, a.port ? a.port : s2::net::kDefaultPort, app.netName, netIdentity(app));
            break;
        case Kind::NetLeave:
            leaveNetwork(app);
            app.start->show(s2::StartScreens::Screen::Network);
            break;
        case Kind::NetLeader:
            if (app.net) app.net->chooseLeader(a.leader);
            break;
        default: break;
    }
}

// The game's introduction video, if the installation has it.
void startIntro(App& app) {
    if (auto d = app.vfs->tryRead("VIDEO/INTRO.SMK")) {
        // The music stops first: opening the video's sound may take a moment.
        if (app.music) app.music->stop();
        try {
            app.intro = std::make_unique<s2::IntroPlayer>(app.renderer, std::move(*d), app.musicOn ? app.musicVolume : 0);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "introduction: %s\n", e.what());
            if (app.music && app.musicOn) app.music->start();
        }
    }
}

// The introduction is over: the music begins.
void endIntro(App& app) {
    app.intro.reset();
    if (app.music && app.musicOn) app.music->start();
}

// The main menu over a running game: the campaign's chapters as opened so far.
// The map editor over everything else, until it is left (Esc, Alt+Q).
void openEditor(App& app) {
    app.editor = std::make_unique<s2::EditorScreen>(app.renderer, *app.ui, *app.vfs, s2::fs::path(userFile("worlds")),
                                                   app.ui->scale() / app.touchUi);
    app.editor->start();
    SDL_StartTextInput(app.window);
}

// "Continue": back to the game being played; on a phone or tablet (which
// may end the app in the background) also the autosave after a new start.
bool resumeFromAutosave(const App& app) {
#if defined(SDL_PLATFORM_IOS)
    return !app.played && s2::fs::exists(slotPath(10));
#else
    (void)app;
    return false;
#endif
}
bool canContinue(const App& app) { return (app.played && app.game != nullptr) || resumeFromAutosave(app); }

void openStartMenu(App& app) {
    std::array<bool, 10> open{};
    for (std::size_t i = 0; i < open.size(); ++i) open[i] = app.progress.open[i];
    app.start->setChapters(open);
    app.start->setCanContinue(canContinue(app));
    app.start->show(s2::StartScreens::Screen::Main);
}

// A game started from the menu: the game's loading picture for a moment (a
// click or key goes on at once); going back to a running game shows none.
void showLoading(App& app, bool resume) {
    if (resume) {
        app.start->show(s2::StartScreens::Screen::None);
        return;
    }
    app.start->showLoading(app.map.landscape, app.continent, static_cast<unsigned>(SDL_GetTicks()), app.map.title);
    app.loadingUntil = SDL_GetTicks() + 1500;
}

// The automatic save's choice in the save window (0 off, 1..4).
int autosaveChoice(const App& app) {
    const auto& c = s2::OptionsWindow::kAutosave;
    const auto at = std::find(c.begin(), c.end(), app.autosaveMinutes);
    return at == c.end() ? 0 : static_cast<int>(at - c.begin());
}

// The ten save slots in the user's data folder; slot 10 is the autosave.
std::string slotPath(int slot) {
    if (slot == 10) return userFile("autosave.s2s");
    char name[32];
    std::snprintf(name, sizeof name, "save%02d.s2s", slot + 1);
    return userFile(name);
}

std::vector<s2::SaveLoadWindow::Slot> saveSlots(const App& app, bool saving) {
    std::vector<s2::SaveLoadWindow::Slot> slots(saving ? 10 : 11);
    if (!saving && app.texts.strings.size() > 555 && app.texts.strings[555]) slots[10].name = *app.texts.strings[555] + ":";
    for (int i = 0; i < static_cast<int>(slots.size()); ++i) {
        std::size_t size = 0;
        if (void* d = SDL_LoadFile((slotPath(i) + ".info").c_str(), &size)) {
            slots[static_cast<std::size_t>(i)].used = true;
            slots[static_cast<std::size_t>(i)].label.assign(static_cast<const char*>(d), size);
            SDL_free(d);
        } else if (std::FILE* f = std::fopen(slotPath(i).c_str(), "rb")) {
            std::fclose(f);
            slots[static_cast<std::size_t>(i)].used = true;
        }
    }
    return slots;
}

// A saved game to share (another phone or tablet opens it): one file, ".s2gsave",
// holding the slot's files: "S2GSAVE1", u32 count, then each part as u32 name
// length, its name (the slot file's suffix: "", ".map", ".info", ".post", ".view"),
// u32 size and its bytes (little-endian).
constexpr std::array<const char*, 5> kSaveParts = {"", ".map", ".info", ".post", ".view"};
constexpr char kShareMagic[8] = {'S', '2', 'G', 'S', 'A', 'V', 'E', '1'};

std::optional<std::string> packSlot(int slot) {
    s2::Bytes out(kShareMagic, kShareMagic + 8);
    auto u32 = [&](std::uint32_t v) {
        for (int k = 0; k < 4; ++k) out.push_back(static_cast<s2::u8>(v >> (8 * k)));
    };
    std::vector<std::pair<std::string, s2::Bytes>> parts;
    for (const char* suffix : kSaveParts) {
        std::size_t size = 0;
        void* d = SDL_LoadFile((slotPath(slot) + suffix).c_str(), &size);
        if (!d) continue;
        parts.push_back({suffix, s2::Bytes(static_cast<const s2::u8*>(d), static_cast<const s2::u8*>(d) + size)});
        SDL_free(d);
    }
    if (parts.empty() || !parts[0].first.empty()) return std::nullopt;  // no game in the slot
    u32(static_cast<std::uint32_t>(parts.size()));
    std::string title;
    for (const auto& [suffix, data] : parts) {
        u32(static_cast<std::uint32_t>(suffix.size()));
        out.insert(out.end(), suffix.begin(), suffix.end());
        u32(static_cast<std::uint32_t>(data.size()));
        out.insert(out.end(), data.begin(), data.end());
        if (suffix == std::string(".info")) title = s2::gameTextToUtf8(std::string(data.begin(), data.end()));
    }
    // Named as the slot shows it: 'Europa'-0:01 -> "Europa 0-01.s2gsave".
    std::string name;
    for (char c : title) {
        if (c == '\'') continue;
        name += c == ':' || c == '/' || c == '\\' ? '-' : c == '-' && !name.empty() && name.back() != ' ' ? ' ' : c;
    }
    if (name.empty()) name = "S2G_Port";
    std::error_code ec;
    const s2::fs::path dir = s2::fs::temp_directory_path(ec) / "s2g-share";
    s2::fs::create_directories(dir, ec);
    const std::string path = (dir / (name + ".s2gsave")).string();
    SDL_IOStream* f = SDL_IOFromFile(path.c_str(), "wb");
    if (!f) return std::nullopt;
    const bool ok = SDL_WriteIO(f, out.data(), out.size()) == out.size();
    SDL_CloseIO(f);
    if (!ok) return std::nullopt;
    return path;
}

// A shared saved game opened with the app: into the first free slot (never
// over a game); the slot, or -1.
int unpackIntoFreeSlot(const std::string& file) {
    std::size_t size = 0;
    void* d = SDL_LoadFile(file.c_str(), &size);
    if (!d) return -1;
    const s2::Bytes in(static_cast<const s2::u8*>(d), static_cast<const s2::u8*>(d) + size);
    SDL_free(d);
    std::size_t at = 0;
    auto u32 = [&](std::uint32_t& v) {
        if (at + 4 > in.size()) return false;
        v = static_cast<std::uint32_t>(in[at] | in[at + 1] << 8 | in[at + 2] << 16 | static_cast<std::uint32_t>(in[at + 3]) << 24);
        at += 4;
        return true;
    };
    if (in.size() < 12 || !std::equal(kShareMagic, kShareMagic + 8, in.begin())) return -1;
    at = 8;
    std::uint32_t count = 0;
    if (!u32(count) || count == 0 || count > kSaveParts.size()) return -1;
    std::vector<std::pair<std::string, s2::Bytes>> parts;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint32_t n = 0, len = 0;
        if (!u32(n) || at + n > in.size()) return -1;
        std::string suffix(in.begin() + static_cast<std::ptrdiff_t>(at), in.begin() + static_cast<std::ptrdiff_t>(at + n));
        at += n;
        if (std::find_if(kSaveParts.begin(), kSaveParts.end(), [&](const char* s) { return suffix == s; }) == kSaveParts.end()) return -1;
        if (!u32(len) || at + len > in.size()) return -1;
        parts.push_back({suffix, s2::Bytes(in.begin() + static_cast<std::ptrdiff_t>(at), in.begin() + static_cast<std::ptrdiff_t>(at + len))});
        at += len;
    }
    if (parts[0].first != "") return -1;
    std::error_code ec;
    for (int slot = 0; slot < 10; ++slot) {
        if (s2::fs::exists(slotPath(slot), ec) || s2::fs::exists(slotPath(slot) + ".info", ec)) continue;
        for (const auto& [suffix, data] : parts) {
            SDL_IOStream* f = SDL_IOFromFile((slotPath(slot) + suffix).c_str(), "wb");
            if (!f) return -1;
            SDL_WriteIO(f, data.data(), data.size());
            SDL_CloseIO(f);
        }
        return slot;
    }
    return -1;
}

// The share button by a slot in the load window: the system's share sheet.
void shareSlot(App& app, int slot) {
    auto path = packSlot(slot);
    if (!path) return;
    const SDL_FRect b = app.saveLoad.lastShareButton();
    const float k = app.ui->scale() / SDL_GetWindowPixelDensity(app.window);  // UI units to the window's points
    if (!s2::shareFile(app.window, *path, {b.x * k, b.y * k, b.w * k, b.h * k})) std::fprintf(stderr, "saved game for sharing: %s\n", path->c_str());
}

// The quick save: one file in the user's data folder.
std::string quickSavePath() { return userFile("quicksave.s2s"); }

bool saveGameTo(App& app, const std::string& path) {
    app.savedAt = app.game->currentTick();
    app.reminded30 = app.reminded60 = false;
    // The map the game was started on, for loading it from the menu, and
    // what the save slots show: the map's title and the game time.
    if (SDL_IOStream* m = SDL_IOFromFile((path + ".map").c_str(), "wb")) {
        SDL_WriteIO(m, app.mapPath.data(), app.mapPath.size());
        SDL_CloseIO(m);
    }
    if (SDL_IOStream* m = SDL_IOFromFile((path + ".info").c_str(), "wb")) {
        const std::uint64_t seconds = app.game->currentTick() / 8;  // about 8 steps a second
        char time[32];
        std::snprintf(time, sizeof time, "-%llu:%02llu", static_cast<unsigned long long>(seconds / 3600), static_cast<unsigned long long>(seconds / 60 % 60));
        // As the game labels its slots: 'title'-H:MM.
        const std::string info = "'" + app.map.title + "'" + time;
        SDL_WriteIO(m, info.data(), info.size());
        SDL_CloseIO(m);
    }
    // The letters in the post (the game keeps them with a saved game too):
    // "unread 1" first if there are new ones (the pigeon), then one a line,
    // kind, player, ship, x, y, building type, time.
    // The map's display switches (as the game keeps its window's state with a
    // save): the construction aid, the houses' names and their status.
    if (SDL_IOStream* m = SDL_IOFromFile((path + ".view").c_str(), "wb")) {
        char line[64];
        const int len = std::snprintf(line, sizeof line, "sites %d\nnames %d\nstatus %d\n", app.showSites ? 1 : 0, app.showNames ? 1 : 0, app.showStatus ? 1 : 0);
        SDL_WriteIO(m, line, static_cast<std::size_t>(len));
        SDL_CloseIO(m);
    }
    if (SDL_IOStream* m = SDL_IOFromFile((path + ".post").c_str(), "wb")) {
        if (app.post.unread()) SDL_WriteIO(m, "unread 1\n", 9);
        for (const s2::PostWindow::Letter& l : app.post.letters()) {
            const s2::Game::Notice& n = l.notice;
            char line[128];
            const int len = std::snprintf(line, sizeof line, "%d %d %d %d %d %d %llu\n", static_cast<int>(n.kind), n.player, n.ship, n.pos.x, n.pos.y, n.buildingType,
                                          static_cast<unsigned long long>(l.tick));
            SDL_WriteIO(m, line, static_cast<std::size_t>(len));
        }
        SDL_CloseIO(m);
    }
    s2::Bytes data = app.game->save();
    SDL_IOStream* f = SDL_IOFromFile(path.c_str(), "wb");
    if (!f) return false;
    bool ok = SDL_WriteIO(f, data.data(), data.size()) == data.size();
    SDL_CloseIO(f);
    return ok;
}

bool loadGameFrom(App& app, const std::string& path) {
    playAlone(app);  // a saved game is played alone (a network game ends here)
    std::size_t size = 0;
    if (void* m = SDL_LoadFile((path + ".map").c_str(), &size)) {
        std::string mapPath(static_cast<const char*>(m), size);
        SDL_free(m);
        if (!mapPath.empty() && mapPath != app.mapPath && !setupGame(app, mapPath, {}, nullptr)) return false;
    }
    void* data = SDL_LoadFile(path.c_str(), &size);
    if (!data) return false;
    try {
        app.game->load(s2::ByteSpan(static_cast<const s2::u8*>(data), size));
        app.post.clear();
        // A chapter's own texts (the diary's), as when it was started.
        app.missionTexts = {};
        if (app.game->mission().active && app.game->mission().textFile >= 0) {
            char textPath[64];
            std::snprintf(textPath, sizeof textPath, "DATA/TXT/MISS_%03d.ENG", app.game->mission().textFile);
            if (auto t = app.vfs->tryRead(textPath)) app.missionTexts = s2::parseTextArchive(*t);
        }
        // The letters kept with it (none with saves of older versions).
        std::size_t postSize = 0;
        std::size_t viewSize = 0;
        if (void* m = SDL_LoadFile((path + ".view").c_str(), &viewSize)) {
            std::istringstream in(std::string(static_cast<const char*>(m), viewSize));
            SDL_free(m);
            std::string key;
            int on = 0;
            while (in >> key >> on) {
                if (key == "sites") app.showSites = on != 0;
                else if (key == "names") app.showNames = on != 0;
                else if (key == "status") app.showStatus = on != 0;
            }
        }
        if (void* m = SDL_LoadFile((path + ".post").c_str(), &postSize)) {
            std::vector<s2::PostWindow::Letter> letters;
            std::istringstream in(std::string(static_cast<const char*>(m), postSize));
            SDL_free(m);
            bool unread = false;
            for (std::string line; std::getline(in, line);) {
                if (line.rfind("unread", 0) == 0) {
                    unread = line != "unread 0";
                    continue;
                }
                int kind = 0, player = 0, ship = 0, x = 0, y = 0, type = 0;
                unsigned long long tick = 0;
                if (std::sscanf(line.c_str(), "%d %d %d %d %d %d %llu", &kind, &player, &ship, &x, &y, &type, &tick) == 7 && kind >= 0 &&
                    kind <= s2::Game::Notice::UnderAttack && tick <= app.game->currentTick())
                    letters.push_back({{player, static_cast<s2::Game::Notice::Kind>(kind), ship, {x, y}, type}, tick});
            }
            app.post.restore(std::move(letters), unread);
        }
        app.savedAt = app.game->currentTick();
        app.reminded30 = app.reminded60 = false;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "could not load %s: %s\n", path.c_str(), e.what());
        SDL_free(data);
        return false;
    }
    SDL_free(data);
    app.roadPlan.reset();
    app.action.close();
    app.info.close();
    return true;
}

// How far a construction site is: the materials built in, of all it needs.
int constructionPercent(const s2::Building& b) {
    const s2::BuildingTypeInfo& t = s2::buildingType(b.type);
    const int need = t.material(0) + t.material(1);
    return need > 0 ? 100 * (b.builtIn[0] + b.builtIn[1]) / need : 0;
}

// C and S: the name of each of the player's houses on the map, and its
// status: how far a site is, how productive a workshop is.
// The game's labels on the player's houses (its rules from the map's object
// pass), centred on the house's node: the name 24 pixels above it, the
// status 16: a site "(under construction)" (549); a workshop without its
// worker "(not occupied)" (544) or stopped (546) in red, else its
// productivity "(n%)" in red, yellow or green (below 15, 50, from 50); a
// military building not occupied (544, red) or its soldiers (550, 551).
void drawHouseLabels(App& app, int w, int h) {
    const float s = app.ui->scale(), zoom = app.view->zoom();
    auto text = [&](std::size_t i) { return i < app.texts.strings.size() && app.texts.strings[i] ? *app.texts.strings[i] : std::string(); };
    constexpr int kWhite = 132, kRed = 137, kYellow = 5, kGreen = 45;
    for (const s2::Building& b : app.game->buildings()) {
        if (!b.used || b.player != app.me) continue;
        const s2::NodePos n{b.pos[0], b.pos[1]};
        if (!app.game->world().seen(n, app.me)) continue;
        const SDL_FPoint p = app.view->screenOf(n);
        if (p.x < -100 || p.y < -60 || p.x > static_cast<float>(w) + 100 || p.y > static_cast<float>(h) + 60) continue;
        const float x = p.x / s;
        auto label = [&](const std::string& t, float up, int colour) {
            app.ui->text(x - app.ui->textWidth(t, s2::Ui::FontSize::Small) / 2, (p.y - up * zoom) / s, t, s2::Ui::FontSize::Small, colour);
        };
        const std::size_t name = static_cast<std::size_t>(50 + b.type);
        if (app.showNames && name < app.names.strings.size() && app.names.strings[name]) label(*app.names.strings[name], 24, kWhite);
        if (!app.showStatus) continue;
        const s2::BuildingTypeInfo& info = s2::buildingType(b.type);
        if (!b.finished) {
            label(text(549), 16, kWhite);
        } else if (info.category() == 1) {
            if (info.workerJob() != 0xFF && !b.workerHome && !b.waiting) label(text(544), 16, kRed);
            else if (b.stopped) label(text(546), 16, kRed);
            else if (info.product() != 0xFF) {
                const int v = b.productivity;
                label("(" + std::to_string(v) + "%)", 16, v < 15 ? kRed : v < 50 ? kYellow : kGreen);
            }
        } else if (info.military()) {
            int inside = 0;
            for (int k : b.soldiers) inside += k;
            if (!b.occupied) label(text(544), 16, kRed);
            else if (inside == 1) label(text(550), 16, kWhite);
            else {
                std::string t = text(551);
                if (auto at = t.find("%d"); at != std::string::npos) t.replace(at, 2, std::to_string(inside));
                label(t, 16, kWhite);
            }
        }
    }
}

// The observation window's view: the map drawn into a texture of its own, with
// the window's middle and zoom (following a figure if it is asked to), the
// main view's camera kept as it was.
void drawObservation(App& app, std::size_t k) {
    if (!app.observes[k].isOpen() || !app.view) return;
    const float s = app.ui->scale();
    const SDL_FRect v = app.observes[k].view();
    const int pw = static_cast<int>(v.w * s), ph = static_cast<int>(v.h * s);
    float tw = 0, th = 0;
    if (app.observeTex[k]) SDL_GetTextureSize(app.observeTex[k], &tw, &th);
    if (!app.observeTex[k] || static_cast<int>(tw) != pw || static_cast<int>(th) != ph) {
        if (app.observeTex[k]) SDL_DestroyTexture(app.observeTex[k]);
        app.observeTex[k] = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, pw, ph);
        if (!app.observeTex[k]) return;
    }
    const s2::u16 f = app.observes[k].following();
    if (f != 0xFFFF) {
        // The same figure still: in its slot, with its job and player, near where it was
        // (a figure gone leaves its slot to the next one made); else the view stays.
        s2::ObservationWindow::Followed& who = app.observes[k].followed();
        const auto& all = app.game->figures().all();
        const s2::Figure* fig = f < all.size() && all[f].used ? &all[f] : nullptr;
        const bool same = fig && static_cast<int>(fig->job) == who.job && fig->player == who.player &&
                          app.game->world().distance(fig->pos, {who.x, who.y}) <= 2;
        if (same) {
            who.x = fig->pos.x, who.y = fig->pos.y;
            app.observes[k].setCenter({static_cast<float>(fig->pos.x), static_cast<float>(fig->pos.y)});
        } else {
            app.observes[k].follow(0xFFFF);
        }
    }
    const SDL_FPoint cam = app.view->camera();
    const float zoom = app.view->zoom();
    app.view->setZoom(SDL_GetWindowPixelDensity(app.window) * app.observes[k].zoom());
    const SDL_FPoint c = app.observes[k].center();
    app.view->centerScreenOn(c.x, c.y, pw, ph);
    SDL_SetRenderTarget(app.renderer, app.observeTex[k]);
    SDL_SetRenderDrawColor(app.renderer, 0, 0, 0, 255);
    SDL_RenderClear(app.renderer);
    app.view->draw(pw, ph, SDL_GetTicks());
    SDL_SetRenderTarget(app.renderer, nullptr);
    app.view->setZoom(zoom);
    app.view->setCamera(cam);
}

// Moves the view to a place; B comes back to where it was.
void jumpTo(App& app, float nodeX, float nodeY, int w, int h);
// H: the view to the player's headquarters.
void goHome(App& app) {
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(app.renderer, &w, &h);
    for (const s2::Building& b : app.game->buildings())
        if (b.used && b.player == app.me && b.type == s2::kBuildingHeadquarters) jumpTo(app, static_cast<float>(b.pos[0]), static_cast<float>(b.pos[1]), w, h);
}
// B: back to where the view was before the last jump.
void goBack(App& app) {
    if (!app.lastPlace) return;
    const SDL_FPoint here = app.view->camera();
    app.view->setCamera(*app.lastPlace);
    app.lastPlace = here;
}

void jumpTo(App& app, float nodeX, float nodeY, int w, int h) {
    app.lastPlace = app.view->camera();
    app.view->centerScreenOn(nodeX, nodeY, w, h);
}

// The game's text of a window title (ONGAME.ENG).
std::string ongameText(const App& app, std::size_t i) {
    return i < app.texts.strings.size() && app.texts.strings[i] ? *app.texts.strings[i] : std::string();
}

SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* ev) {
    auto* app = static_cast<App*>(appstate);
    float density = SDL_GetWindowPixelDensity(app->window);
    if (app->editor && ev->type != SDL_EVENT_QUIT) {
        // The map editor has the screen; leaving it ends the program, as the
        // game's editor (a program of its own) does.
        if (app->editor->event(*ev, density) == s2::EditorScreen::Result::Leave) return SDL_APP_SUCCESS;
        return SDL_APP_CONTINUE;
    }
    switch (ev->type) {
        case SDL_EVENT_QUIT: return SDL_APP_SUCCESS;
        case SDL_EVENT_DROP_FILE: {
            // A shared saved game opened with the app (AirDrop, Messages, Mail,
            // Files): into a free slot, and the load window shows it.
            const std::string file = ev->drop.data ? ev->drop.data : "";
            if (file.size() > 8 && SDL_strcasecmp(file.c_str() + file.size() - 8, ".s2gsave") == 0 && app->sharedTaken.insert(file).second) {
                const int slot = unpackIntoFreeSlot(file);
                std::fprintf(stderr, slot >= 0 ? "shared game %s into slot %d\n" : "shared game %s: no free slot or not a saved game\n", file.c_str(), slot + 1);
                app->saveLoad.open(false, saveSlots(*app, false));
            }
            break;
        }
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            // Back in front: the game's sound again (other apps' pauses). Once:
            // SDL hands the event over twice.
            if (!app->away) break;
            app->away = false;
            s2::setAudioSessionActive(true);
            if (app->sound) app->sound->suspend(false);
            if (app->midi) app->midi->suspend(false);
            if (app->cd) app->cd->suspend(false);
            break;
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
            // Once (SDL hands the event over twice; letting go a second time would
            // take the sound back for a moment and stop the others again).
            if (app->away) break;
            app->away = true;
            // Going away (still in front, the sound still the game's): its sound
            // devices closed (a paused one still runs) and the sound let go, so
            // that other apps may go on with theirs. Once in the background it is
            // too late: iOS stops the game's sound itself and the others stay paused.
            if (app->sound) app->sound->suspend(true);
            if (app->midi) app->midi->suspend(true);
            if (app->cd) app->cd->suspend(true);
            s2::setAudioSessionActive(false);
            [[fallthrough]];
        case SDL_EVENT_TERMINATING:
            // A phone or tablet may end the app while it is in the background:
            // the game goes into the autosave slot (the load window's last).
            if (app->played && app->game && !app->game->over()) {
                saveGameTo(*app, slotPath(10));
                app->lastAutosave = app->game->currentTick();
                saveOptions(*app);
            }
            break;
        case SDL_EVENT_TEXT_INPUT:
            if (app->start->typing()) app->start->typeText(ev->text.text);
            break;
        case SDL_EVENT_KEY_DOWN:
            if (app->intro) {
                endIntro(*app);  // any key ends the introduction
                break;
            }
            if (app->start->typing()) {
                if (auto a = app->start->typeKey(ev->key.key)) netAction(*app, *a);
                if (!app->start->typing()) SDL_StopTextInput(app->window);
                break;
            }
            if (app->start->screen() == s2::StartScreens::Screen::Title || app->start->screen() == s2::StartScreens::Screen::ChapterEnd) {
                app->start->show(s2::StartScreens::Screen::Main);  // any key, as in the game
                break;
            }
            if (app->start->screen() == s2::StartScreens::Screen::Loading) {
                app->start->show(s2::StartScreens::Screen::None);
                break;
            }
            if (app->textFile.isOpen() && (ev->key.key == SDLK_PAGEUP || ev->key.key == SDLK_PAGEDOWN)) {
                app->textFile.page(ev->key.key == SDLK_PAGEUP ? -1 : 1);
                break;
            }
            // In the post: Delete, G (go there), + and - (next, previous letter).
            if (app->post.isOpen() && app->start->screen() == s2::StartScreens::Screen::None) {
                int b = -1;
                switch (ev->key.key) {
                    case SDLK_DELETE: b = 5; break;
                    case SDLK_G: b = 4; break;
                    case SDLK_EQUALS:
                    case SDLK_PLUS:
                    case SDLK_KP_PLUS: b = 2; break;
                    case SDLK_MINUS:
                    case SDLK_KP_MINUS: b = 1; break;
                    default: break;
                }
                if (b >= 0) {
                    int w = 0, h = 0;
                    SDL_GetRenderOutputSize(app->renderer, &w, &h);
                    if (auto p = app->post.press(b)) jumpTo(*app, static_cast<float>(p->x), static_cast<float>(p->y), w, h);
                    break;
                }
            }
            if (ev->key.key == SDLK_Q && (ev->key.mod & SDL_KMOD_ALT)) {  // Alt-Q: out of the game (asked in a game)
                if (!app->game || app->start->screen() != s2::StartScreens::Screen::None) return SDL_APP_SUCCESS;
                app->confirm.openEndGame(app->game->mission().active);
                break;
            }
            // The game's cheat: "winter" typed switches it on or off.
            if (ev->key.key >= SDLK_A && ev->key.key <= SDLK_Z && !(ev->key.mod & (SDL_KMOD_ALT | SDL_KMOD_CTRL | SDL_KMOD_GUI))) {
                app->typed += static_cast<char>('a' + (ev->key.key - SDLK_A));
                if (app->typed.size() > 6) app->typed.erase(0, app->typed.size() - 6);
                if (app->typed == "winter") {
                    app->cheat = !app->cheat, app->typed.clear();
                    if (app->sound) app->sound->play(58);
                    if (!app->cheat && app->speed > 2) app->speed = 1;
                }
            }
            if (app->cheat && (ev->key.mod & SDL_KMOD_ALT) && ev->key.key >= SDLK_1 && ev->key.key <= SDLK_6) {
                static constexpr int kSpeeds[6] = {1, 2, 5, 10, 25, 100};
                if (!gamePaused(*app)) setSpeed(*app, kSpeeds[ev->key.key - SDLK_1]);
                break;
            }
            // A mission message: Return or Esc is Continue.
            if (app->messages.isOpen() && (ev->key.key == SDLK_RETURN || ev->key.key == SDLK_KP_ENTER || ev->key.key == SDLK_ESCAPE)) {
                app->messages.close();
                break;
            }
            switch (ev->key.key) {
                case SDLK_W:  // Alt-W closes the active window, as Esc does
                    if (!(ev->key.mod & SDL_KMOD_ALT)) break;
                    [[fallthrough]];
                case SDLK_ESCAPE:
                    if (app->start->screen() == s2::StartScreens::Screen::Main) {
                        if (app->game) app->start->show(s2::StartScreens::Screen::None);
                    } else if (app->start->screen() != s2::StartScreens::Screen::None) {
                        app->start->show(s2::StartScreens::Screen::Main);
                    } else if (app->roadPlan) {
                        app->roadPlan.reset();
                    } else if (app->confirm.isOpen()) app->confirm.close();
                    else if (app->textFile.isOpen()) app->textFile.close();
                    else if (app->observes[1].isOpen()) app->observes[1].close();
                    else if (app->observes[0].isOpen()) app->observes[0].close();
                    else if (app->helpLine.isOpen()) app->helpLine.close();
                    else if (app->musicWindow.isOpen()) app->musicWindow.close();
                    else if (app->post.isOpen()) app->post.close();
                    else if (app->shipList.isOpen()) app->shipList.close();
                    else if (app->attackWin.isOpen()) app->attackWin.close();
                    else if (app->info.isOpen()) app->info.close();
                    else if (app->action.isOpen()) app->action.close();
                    else if (app->settings.isOpen()) app->settings.close();
                    else if (app->stats.isOpen()) app->stats.close();
                    else if (app->inventory.isOpen()) app->inventory.close();
                    else if (app->buildingList.isOpen()) app->buildingList.close();
                    else if (app->saveLoad.isOpen()) app->saveLoad.close();
                    else if (app->options.isOpen()) app->options.close();
                    else if (app->mainMenu.isOpen()) app->mainMenu.close();
                    else if (app->campaign.isOpen()) app->campaign.close();
                    else {
                        // Nothing open: to the main menu; "continue" comes back.
                        openStartMenu(*app);
                    }
                    break;
                case SDLK_SPACE: app->showSites = !app->showSites; break;  // the building sites
                case SDLK_P:
                case SDLK_PAUSE: togglePause(*app); break;
                case SDLK_N:
                    if (app->post.isOpen()) app->post.close();
                    else app->post.open();
                    break;
                case SDLK_I: app->helpLine.toggle(); break;  // the game's help line
                case SDLK_H: goHome(*app); break;
                case SDLK_B: goBack(*app); break;
                case SDLK_Z:
                case SDLK_Y: {
                    // The game's zoom: the view at twice its size, or back (kept centred).
                    int ow = 0, oh = 0;
                    SDL_GetRenderOutputSize(app->renderer, &ow, &oh);
                    const SDL_FRect v = app->view->viewInNodes(ow, oh);
                    const float base = SDL_GetWindowPixelDensity(app->window);
                    app->view->setZoom(app->view->zoom() >= 1.5f * base ? base : 2 * base);
                    app->view->centerScreenOn(v.x + v.w / 2, v.y + v.h / 2, ow, oh);
                    break;
                }
                case SDLK_V:  // acceleration: double speed on or off
                    if (!gamePaused(*app)) setSpeed(*app, app->speed == 1 ? 2 : 1);
                    break;
                case SDLK_C: app->showNames = !app->showNames; break;
                case SDLK_S: app->showStatus = !app->showStatus; break;
                case SDLK_L: app->showMinimap = !app->showMinimap; break;
                case SDLK_M:
                    if (app->mainMenu.isOpen()) app->mainMenu.close();
                    else app->mainMenu.open();
                    break;
                case SDLK_T:  // (the port's own: the statistics)
                    if (app->stats.isOpen()) app->stats.close();
                    else app->stats.open();
                    break;
                case SDLK_F1: app->saveLoad.open(false, saveSlots(*app, false)); break;
                case SDLK_F2: app->saveLoad.open(true, saveSlots(*app, true), autosaveChoice(*app)); break;
                case SDLK_F8:
                    if (auto d = app->vfs->tryRead("DATA/TXT2/KEYS.ENG")) app->textFile.open(ongameText(*app, 182), *d);
                    break;
                case SDLK_F9:
                    if (auto d = app->vfs->tryRead("README.TXT")) app->textFile.open(ongameText(*app, 172), *d);
                    break;
                case SDLK_F10:
                case SDLK_F11:
                    if (app->musicWindow.isOpen() && app->musicWindow.cd() == (ev->key.key == SDLK_F10)) app->musicWindow.close();
                    else app->musicWindow.open(ev->key.key == SDLK_F10, app->cdTracks);
                    break;
                case SDLK_F12:
                    if (app->options.isOpen()) app->options.close();
                    else {
                        app->options.setState(app->effectsOn, app->musicOn, (SDL_GetWindowFlags(app->window) & SDL_WINDOW_FULLSCREEN) != 0, app->effectsVolume, app->musicVolume, app->autosaveMinutes);
                        app->options.open();
                    }
                    break;
                case SDLK_F5:  // (the port's own: quick save and load)
                    if (saveGameTo(*app, quickSavePath())) std::fprintf(stderr, "saved to %s\n", quickSavePath().c_str());
                    break;
                case SDLK_F6:
                    if (lockstepOf(*app)) break;  // not in a network game: it would end it
                    if (loadGameFrom(*app, quickSavePath())) std::fprintf(stderr, "loaded %s\n", quickSavePath().c_str());
                    break;
                case SDLK_BACKSPACE:
                    if (app->roadPlan && !app->roadPlan->undo()) app->roadPlan.reset();
                    break;
                case SDLK_LEFT: app->view->scrollBy(-kKeyScrollPx * density, 0); break;
                case SDLK_RIGHT: app->view->scrollBy(kKeyScrollPx * density, 0); break;
                case SDLK_UP: app->view->scrollBy(0, -kKeyScrollPx * density); break;
                case SDLK_DOWN: app->view->scrollBy(0, kKeyScrollPx * density); break;
                case SDLK_EQUALS:
                case SDLK_KP_PLUS: app->view->setZoom(app->view->zoom() * kZoomStep); break;
                case SDLK_MINUS:
                case SDLK_KP_MINUS: app->view->setZoom(app->view->zoom() / kZoomStep); break;
                case SDLK_F3:  // (the port's own: build mode, [ and ] pick the type)
                    app->buildMode = !app->buildMode;
                    app->roadPlan.reset();
                    updateTitle(*app);
                    break;
                case SDLK_LEFTBRACKET:
                case SDLK_RIGHTBRACKET:
                    if (app->buildMode) {
                        int step = ev->key.key == SDLK_RIGHTBRACKET ? 1 : -1;
                        // Every type but the headquarters.
                        do app->buildType = (app->buildType + step + s2::kBuildingTypes) % s2::kBuildingTypes;
                        while (app->buildType == s2::kBuildingHeadquarters);
                        updateTitle(*app);
                    }
                    break;
                default: break;
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN: {
            if (app->intro) {
                endIntro(*app);  // a click ends the introduction
                break;
            }
            float sx = ev->button.x * density, sy = ev->button.y * density;
            if (app->start->screen() != s2::StartScreens::Screen::None) {
                app->pressed = false;  // a press on the start screens is no click in the game
                int sw = 0, sh = 0;
                SDL_GetRenderOutputSize(app->renderer, &sw, &sh);
                const float us = app->ui->scale();
                if (app->saveLoad.isOpen()) {
                    // The load window over the menu.
                    bool inside = false;
                    if (auto slot = app->saveLoad.click(sx / us, sy / us, static_cast<float>(sw) / us, static_cast<float>(sh) / us, &inside)) {
                        if (*slot >= s2::SaveLoadWindow::kShare) shareSlot(*app, *slot - s2::SaveLoadWindow::kShare);
                        else if (loadGameFrom(*app, slotPath(*slot))) showLoading(*app, false);
                    }
                    if (!inside) app->saveLoad.close();
                    break;
                }
                // A button acts when let go of over it (see SDL_EVENT_MOUSE_BUTTON_UP).
                if (!app->startRelease) {
                    app->start->press(sx / us, sy / us, static_cast<float>(sw) / us, static_cast<float>(sh) / us);
                    break;
                }
                app->startRelease = false;
                auto a = app->start->click(sx / us, sy / us, static_cast<float>(sw) / us, static_cast<float>(sh) / us);
                if (!a) break;
                using Kind = s2::StartScreens::Action::Kind;
                bool started = false;
                switch (a->kind) {
                    case Kind::Quit: return SDL_APP_SUCCESS;
                    case Kind::Intro: startIntro(*app); break;
                    case Kind::Continue:
                        // After a new start on a tablet: the game saved when the app went away.
                        started = !resumeFromAutosave(*app) || loadGameFrom(*app, slotPath(10));
                        break;
                    case Kind::Load: app->saveLoad.open(false, saveSlots(*app, false)); break;  // the game's load window
                    case Kind::Fullscreen:
                        SDL_SetWindowFullscreen(app->window, (SDL_GetWindowFlags(app->window) & SDL_WINDOW_FULLSCREEN) == 0);
                        break;
                    case Kind::Campaign: playAlone(*app), started = loadMission(*app, a->mission); break;
                    case Kind::World: playAlone(*app), started = startContinent(*app, a->mission); break;
                    case Kind::FreeGame:
                        if (a->network && app->net) {
                            // The host starts its network game: everyone gets the map, the seed and the setup.
                            try {
                                std::mt19937 rng(static_cast<std::uint32_t>(SDL_GetTicks() ^ (SDL_GetTicksNS() << 7)));
                                const std::uint32_t seed = rng() | 1, shuffle = rng();
                                if (!a->savedGame.empty()) {
                                    // A saved game: everyone gets it and its map, and goes on from its step.
                                    std::size_t size = 0;
                                    void* d = SDL_LoadFile(a->savedGame.c_str(), &size);
                                    if (!d) throw std::runtime_error("cannot read " + a->savedGame);
                                    const s2::Bytes saved(static_cast<const s2::u8*>(d), static_cast<const s2::u8*>(d) + size);
                                    SDL_free(d);
                                    app->net->start(readMapFile(*app, app->net->lobby().map), seed, shuffle, saved, app->netSaveTick);
                                } else {
                                    app->net->start(readMapFile(*app, a->map), seed, shuffle);
                                }
                                if (auto info = app->net->takeStart()) startNetworkGame(*app, *info);
                            } catch (const std::exception& e) {
                                std::fprintf(stderr, "network game: %s\n", e.what());
                            }
                            break;
                        }
                        playAlone(*app);
                        app->leaders = a->leaders;
                        app->freeSetup = {a->alliances, a->startGoods, a->exploration, a->randomStart, static_cast<std::uint32_t>(SDL_GetTicks())};
                        started = setupGame(*app, a->map, {}, &a->players);
                        if (started) app->game->setObjective(static_cast<s2::Game::Objective>(a->objective));
                        break;
                    case Kind::NetHost:
                    case Kind::NetJoin:
                    case Kind::NetLeave:
                    case Kind::NetLeader: netAction(*app, *a); break;
                }
                // Typing the host's address: the keyboard (on a phone or tablet the system's).
                if (app->start->typing()) SDL_StartTextInput(app->window);
                if (started) showLoading(*app, a->kind == Kind::Continue);
                break;
            }
            // A window's title bar: the window is picked up and moved.
            if (ev->button.button == SDL_BUTTON_LEFT && app->ui->grab(sx / app->ui->scale(), sy / app->ui->scale())) {
                const std::uint64_t now = SDL_GetTicks();
                if (app->touch && app->ui->grabbed() == app->titleTapped && now - app->titleTapAt < 400 &&
                    std::abs(sx - app->titleTapX) < 30 * density && std::abs(sy - app->titleTapY) < 30 * density) {
                    app->closeTap = app->ui->grabbed() ? std::optional<SDL_FPoint>(app->ui->grabbedClose()) : std::nullopt;
                    app->pressX = sx, app->pressY = sy;
                    app->titleTapped = nullptr;
                } else {
                    app->titleTapped = app->ui->grabbed(), app->titleTapAt = now, app->titleTapX = sx, app->titleTapY = sy;
                }
                break;
            }
            if (app->showMinimap) {
                int w = 0, h = 0;
                SDL_GetRenderOutputSize(app->renderer, &w, &h);
                const float us = app->ui->scale(), ux = sx / us, uy = sy / us;
                const bool touch = app->touch;
                const SDL_FRect f = app->mapMove.moved(mapWindowFrame(static_cast<float>(w) / us, static_cast<float>(h) / us, app->minimap->aspect(), touch));
                auto in = [&](SDL_FRect r) { return ux >= r.x && ux < r.x + r.w && uy >= r.y && uy < r.y + r.h; };
                if (in(f)) {
                    if (in(s2::Ui::closeButton(f))) {
                        app->showMinimap = false;
                        break;
                    }
                    s2::Minimap::Layers l = app->minimap->layers();
                    bool* toggles[4] = {&l.territory, &l.buildings, &l.roads, &l.zoom};
                    for (int i = 0; i < 4; ++i)
                        if (in(mapWindowButton(f, i))) {
                            *toggles[i] = !*toggles[i];
                            app->minimap->update(app->game->world(), app->fogPlayer, l);
                        }
                    for (int i = 0; touch && i < kTouchButtons; ++i)
                        if (in(mapWindowTouchButton(f, i))) switch (i) {
                                case 0: togglePause(*app); break;
                                case 1:
                                    if (!gamePaused(*app)) setSpeed(*app, app->speed == 1 ? 2 : 1);
                                    break;
                                case 2: goHome(*app); break;
                                default: goBack(*app); break;
                            }
                    if (auto node = app->minimap->nodeAt(sx, sy)) jumpTo(*app, node->x, node->y, w, h);
                    break;
                }
            }
            {
                // In the observation window's view (not on its buttons, which are along its
                // bottom): a drag moves what it shows.
                const float us = app->ui->scale();
                for (int k = 1; k >= 0 && app->observeDragging < 0; --k) {
                    const s2::ObservationWindow& o = app->observes[static_cast<std::size_t>(k)];
                    const SDL_FRect v = o.view();
                    if (o.isOpen() && sx / us >= v.x && sx / us < v.x + v.w && sy / us >= v.y && sy / us < v.y + v.h - 40) app->observeDragging = k;
                }
                if (app->observeDragging < 0) app->dragging = true;
            }
            app->pressed = true;
            app->pressX = sx, app->pressY = sy;
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            app->dragging = false;
            app->observeDragging = -1;
            if (app->start->screen() != s2::StartScreens::Screen::None && !app->intro && !app->saveLoad.isOpen()) {
                app->pressed = false;  // released on the start screens: nothing in the game
                int sw = 0, sh = 0;
                SDL_GetRenderOutputSize(app->renderer, &sw, &sh);
                const float us = app->ui->scale(), sx = ev->button.x * density, sy = ev->button.y * density;
                if (!app->start->release(sx / us, sy / us, static_cast<float>(sw) / us, static_cast<float>(sh) / us)) break;
                // Let go of on the button it was pressed on: the click, at this point.
                SDL_Event click = *ev;
                click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                app->startRelease = true;
                return SDL_AppEvent(appstate, &click);
            }
            if (app->start->screen() != s2::StartScreens::Screen::None || app->intro) {
                app->pressed = false;  // released on the start screens: nothing in the game
                break;
            }
            if (app->ui->dragging()) {
                app->ui->release();
                app->pressed = false;
                if (!app->closeTap) break;
            }
            float sx = ev->button.x * density, sy = ev->button.y * density;
            bool click = app->pressed && std::abs(sx - app->pressX) < 6 * density && std::abs(sy - app->pressY) < 6 * density;
            if (app->closeTap) {
                // A title bar tapped twice: its close button, as if tapped.
                const float us = app->ui->scale();
                sx = app->closeTap->x * us, sy = app->closeTap->y * us;
                click = true;
                app->closeTap.reset();
                if (app->showMinimap) {
                    int mw = 0, mh = 0;
                    SDL_GetRenderOutputSize(app->renderer, &mw, &mh);
                    const SDL_FRect f = app->mapMove.moved(mapWindowFrame(static_cast<float>(mw) / us, static_cast<float>(mh) / us, app->minimap->aspect(), app->touch));
                    const SDL_FRect c = s2::Ui::closeButton(f);
                    if (sx / us >= c.x && sx / us < c.x + c.w && sy / us >= c.y && sy / us < c.y + c.h) {
                        app->showMinimap = false;  // the map's window takes its close button on the press
                        break;
                    }
                }
            }
            app->pressed = false;
            if (!click) break;
            if (ev->button.button == SDL_BUTTON_RIGHT) {
                app->roadPlan.reset();
                app->action.close();
                app->info.close();
                break;
            }
            // A mission message (drawn over everything, the bar too) takes the clicks until Continue.
            if (app->messages.isOpen()) {
                int ow = 0, oh = 0;
                SDL_GetRenderOutputSize(app->renderer, &ow, &oh);
                const float us = app->ui->scale();
                app->messages.click(sx / us, sy / us, static_cast<float>(ow) / us, static_cast<float>(oh) / us);
                break;  // a mission message takes the clicks until Continue
            }
            {
                // The menu bar at the bottom.
                int sw = 0, sh = 0;
                SDL_GetRenderOutputSize(app->renderer, &sw, &sh);
                float us = app->ui->scale();
                float uw = static_cast<float>(sw) / us, uh = static_cast<float>(sh) / us;
                if (app->menu.contains(sx / us, sy / us, uw, uh)) {
                    if (auto m = app->menu.click(sx / us, sy / us, uw, uh)) {
                        switch (*m) {
                            case s2::MenuBar::Action::Map: app->showMinimap = !app->showMinimap; break;
                            case s2::MenuBar::Action::Quality: app->showSites = !app->showSites; break;
                            case s2::MenuBar::Action::Menu:  // a second tap closes it, as the post's and the map's do
                                if (app->mainMenu.isOpen()) app->mainMenu.close();
                                else app->mainMenu.open();
                                break;
                            case s2::MenuBar::Action::Post:
                                if (app->post.isOpen()) app->post.close();
                                else app->post.open();
                                break;
                        }
                    }
                    break;
                }
            }
            if (app->campaign.isOpen()) {
                int sw = 0, sh = 0;
                SDL_GetRenderOutputSize(app->renderer, &sw, &sh);
                float us = app->ui->scale();
                bool inside = false;
                if (auto m = app->campaign.click(sx / us, sy / us, static_cast<float>(sw) / us, static_cast<float>(sh) / us, &inside)) {
                    if (loadMission(*app, *m)) app->campaign.close();
                } else if (!inside) {
                    app->campaign.close();
                }
                break;
            }
            if (app->confirm.isOpen()) {
                int cw = 0, ch = 0;
                SDL_GetRenderOutputSize(app->renderer, &cw, &ch);
                const float us = app->ui->scale();
                bool inside = false;
                using C = s2::ConfirmWindow::Choice;
                const C c = app->confirm.click(sx / us, sy / us, static_cast<float>(cw) / us, static_cast<float>(ch) / us, &inside);
                if (app->confirm.endGame()) {
                    if (c == C::DoIt) return SDL_APP_SUCCESS;
                    if (c == C::Save) app->saveLoad.open(true, saveSlots(*app, true), autosaveChoice(*app));
                } else if (app->confirm.building() < app->game->buildings().size()) {
                    const s2::Building& b = app->game->buildings()[app->confirm.building()];
                    if (c == C::DoIt && b.used) submitCommand(*app, s2::cmd::DestroyBuilding{app->me, {b.pos[0], b.pos[1]}});
                    if (c == C::GoTo && b.used) jumpTo(*app, static_cast<float>(b.pos[0]), static_cast<float>(b.pos[1]), cw, ch);
                }
                if (inside) break;
            }
            {
                int sw = 0, sh = 0;
                SDL_GetRenderOutputSize(app->renderer, &sw, &sh);
                const float us = app->ui->scale(), ux = sx / us, uy = sy / us, uw = static_cast<float>(sw) / us, uh = static_cast<float>(sh) / us;
                bool inside = false;
                if (app->mainMenu.isOpen()) {
                    using Item = s2::MainMenuWindow::Item;
                    using Page = s2::SettingsWindow::Page;
                    if (auto it = app->mainMenu.click(ux, uy, uw, uh, &inside)) {
                        switch (*it) {
                            case Item::Distribution: app->settings.open(Page::Distribution); break;
                            case Item::Transport: app->settings.open(Page::Transport); break;
                            case Item::Tools: app->settings.open(Page::Tools); break;
                            case Item::Military: app->settings.open(Page::Military); break;
                            case Item::Statistics: app->stats.open(); break;
                            case Item::WareStatistics: app->stats.openWares(); break;
                            case Item::Buildings: app->buildingList.open(false); break;
                            case Item::Productivity: app->buildingList.open(true); break;
                            case Item::Inventory: app->inventory.open(); break;
                            case Item::Ships: app->shipList.open(); break;
                            case Item::Options:
                                app->options.setState(app->effectsOn, app->musicOn, (SDL_GetWindowFlags(app->window) & SDL_WINDOW_FULLSCREEN) != 0, app->effectsVolume, app->musicVolume, app->autosaveMinutes);
                                app->options.open();
                                break;
                        }
                    }
                    if (inside) break;
                }
                if (app->options.isOpen()) {
                    using O = s2::OptionsWindow::Item;
                    if (auto it = app->options.click(ux, uy, uw, uh, &inside)) {
                        switch (*it) {
                            case O::Save:
                            case O::Load:
                                app->options.close();
                                app->saveLoad.open(*it == O::Save, saveSlots(*app, *it == O::Save));
                                break;
                            case O::Effects: app->effectsOn = !app->effectsOn; break;
                            case O::Keyboard:
                                if (auto d = app->vfs->tryRead("DATA/TXT2/KEYS.ENG")) app->textFile.open(ongameText(*app, 182), *d);
                                break;
                            case O::ReadMe:
                                if (auto d = app->vfs->tryRead("README.TXT")) app->textFile.open(ongameText(*app, 172), *d);
                                break;
                            case O::Music:
                                app->musicOn = !app->musicOn;
                                if (app->music) app->musicOn ? app->music->start() : app->music->stop();
                                break;
                            case O::Fullscreen:
                                SDL_SetWindowFullscreen(app->window, (SDL_GetWindowFlags(app->window) & SDL_WINDOW_FULLSCREEN) == 0);
                                break;
                            case O::MainMenu: app->options.close(); openStartMenu(*app); break;
                            case O::Quit: app->options.close(); app->confirm.openEndGame(app->game->mission().active); break;
                            case O::CdPlayer:
                            case O::MidiPlayer:
                                app->options.close();
                                app->musicWindow.open(*it == O::CdPlayer, app->cdTracks);
                                break;
                            case O::EffectsVolume:
                                app->effectsVolume = app->options.clickedVolume();
                                if (app->sound) app->sound->setVolume(app->effectsVolume);
                                break;
                            case O::Autosave: {
                                const auto& c = s2::OptionsWindow::kAutosave;
                                auto at = std::find(c.begin(), c.end(), app->autosaveMinutes);
                                app->autosaveMinutes = at == c.end() || at + 1 == c.end() ? c[0] : *(at + 1);
                                app->lastAutosave = app->game ? app->game->currentTick() : 0;
                                break;
                            }
                            case O::MusicVolume:
                                app->musicVolume = app->options.clickedVolume();
                                if (app->music) app->music->setVolume(app->musicVolume);
                                break;
                        }
                        saveOptions(*app);
                        app->options.setState(app->effectsOn, app->musicOn, (SDL_GetWindowFlags(app->window) & SDL_WINDOW_FULLSCREEN) != 0, app->effectsVolume, app->musicVolume, app->autosaveMinutes);
                    }
                    if (inside) break;
                }
                if (app->gameOver.isOpen()) {
                    if (auto it = app->gameOver.click(ux, uy, uw, uh, &inside))
                        if (*it == s2::GameOverWindow::Item::End) {
                            openStartMenu(*app);
                            if (app->continentWon)
                                app->start->showContinentWon(std::all_of(app->conquered.begin(), app->conquered.end(), [](bool c) { return c; }));
                        }
                    break;  // the window holds the game until answered
                }
                if (app->saveLoad.isOpen()) {
                    if (auto slot = app->saveLoad.click(ux, uy, uw, uh, &inside)) {
                        if (*slot >= s2::SaveLoadWindow::kShare) {
                            shareSlot(*app, *slot - s2::SaveLoadWindow::kShare);
                        } else if (*slot >= s2::SaveLoadWindow::kAutosave) {
                            // The automatic save's choice: off, 15, 30, 60 or 120 minutes.
                            app->autosaveMinutes = s2::OptionsWindow::kAutosave[static_cast<std::size_t>(*slot - s2::SaveLoadWindow::kAutosave)];
                            app->lastAutosave = app->game ? app->game->currentTick() : 0;
                            saveOptions(*app);
                        } else if (app->saveLoad.saving()) saveGameTo(*app, slotPath(*slot));
                        else loadGameFrom(*app, slotPath(*slot));
                    }
                    if (inside) break;
                }
                // A window's question mark: the game's help on it (HELP1000..1010,
                // in a window as wide as the game's table has it).
                if (auto help = app->ui->helpAt(ux, uy)) {
                    static constexpr int kWidth[11] = {240, 260, 330, 260, 260, 290, 290, 290, 320, 320, 320};
                    char path[40];
                    std::snprintf(path, sizeof path, "DATA/ONLINE/HELP%04d.ENG", *help);
                    const float width = *help >= 1000 && *help <= 1010 ? static_cast<float>(kWidth[*help - 1000]) : 280.0f;
                    if (auto d = app->vfs->tryRead(path)) app->textFile.openHelp(ongameText(*app, 183), *d, width);
                    break;
                }
                for (int k = 1; k >= 0 && !inside; --k) {
                    s2::ObservationWindow& o = app->observes[static_cast<std::size_t>(k)];
                    if (!o.isOpen()) continue;
                    if (auto a = o.click(ux, uy, &inside)) {
                        if (*a == s2::ObservationWindow::Action::GoTo) {
                            const SDL_FPoint c = o.center();
                            jumpTo(*app, c.x, c.y, sw, sh);
                        } else {
                            // Follow the figure nearest the middle of what it shows.
                            const SDL_FPoint c = o.center();
                            float best = 1e9f;
                            s2::u16 pick = 0xFFFF;
                            const auto& all = app->game->figures().all();
                            for (std::size_t i = 0; i < all.size(); ++i) {
                                if (!all[i].used || all[i].job == s2::FigureJob::Animal) continue;
                                const float dx = static_cast<float>(all[i].pos.x) - c.x, dy = static_cast<float>(all[i].pos.y) - c.y;
                                if (dx * dx + dy * dy < best) best = dx * dx + dy * dy, pick = static_cast<s2::u16>(i);
                            }
                            if (best < 64) {
                                o.follow(pick);
                                o.followed() = {static_cast<int>(all[pick].job), all[pick].player, all[pick].pos.x, all[pick].pos.y};
                            }
                        }
                    }
                }
                if (inside) break;
                if (app->textFile.isOpen()) {
                    app->textFile.click(ux, uy, uw, uh, &inside);
                    if (inside) break;
                }
                if (app->helpLine.isOpen()) {
                    app->helpLine.click(ux, uy, uw, uh, &inside);
                    if (inside) break;
                }
                if (app->musicWindow.isOpen()) {
                    using MA = s2::MusicWindow::Action;
                    if (auto a = app->musicWindow.click(ux, uy, uw, uh, &inside)) {
                        s2::MusicPlayer* player = app->musicWindow.cd() ? app->cd.get() : app->midi.get();
                        switch (a->kind) {
                            case MA::Kind::Play: playMusic(*app, player, static_cast<std::size_t>(a->index)); break;
                            case MA::Kind::Stop:
                                if (app->music) app->music->stop();
                                break;
                            case MA::Kind::Order:
                                if (!app->cd) break;
                                app->cd->setOrder(a->order == s2::MusicWindow::Order::Single   ? s2::MusicPlayer::Order::Repeat
                                                  : a->order == s2::MusicWindow::Order::Normal ? s2::MusicPlayer::Order::Next
                                                                                               : s2::MusicPlayer::Order::Random);
                                // The random mode starts a track at once, as the game's does.
                                if (a->order == s2::MusicWindow::Order::Random)
                                    playMusic(*app, app->cd.get(), static_cast<std::size_t>(SDL_GetTicks() % app->cdTracks.size()));
                                break;
                        }
                    }
                    if (inside) break;
                }
                if (app->post.isOpen()) {
                    if (auto a = app->post.click(ux, uy, app->game->mission().active, uw, uh, &inside)) {
                        using PK = s2::PostWindow::Action::Kind;
                        if (a->kind == PK::GoTo) jumpTo(*app, static_cast<float>(a->pos.x), static_cast<float>(a->pos.y), sw, sh);
                        else if (a->kind == PK::Mission) app->messages.reshow();
                        else app->saveLoad.open(true, saveSlots(*app, true), autosaveChoice(*app));
                    }
                    if (inside) break;
                }
                if (app->shipList.isOpen()) {
                    if (auto a = app->shipList.click(ux, uy, *app->game, app->me, uw, uh, &inside)) {
                        if (a->command) submitCommand(*app, *a->command);
                        if (a->goTo) jumpTo(*app, static_cast<float>(a->goTo->x), static_cast<float>(a->goTo->y), sw, sh);
                    }
                    if (inside) break;
                }
                if (app->attackWin.isOpen()) {
                    if (auto a = app->attackWin.click(ux, uy, *app->game, app->me, uw, uh, &inside)) submitCommand(*app, *a);
                    if (inside) break;
                }
                if (app->inventory.isOpen()) {
                    app->inventory.click(ux, uy, uw, uh, &inside);
                    if (inside) break;
                }
                if (app->buildingList.isOpen()) {
                    app->buildingList.click(ux, uy, uw, uh, &inside);
                    if (inside) break;
                }
            }
            if (app->stats.isOpen()) {
                int sw = 0, sh = 0;
                SDL_GetRenderOutputSize(app->renderer, &sw, &sh);
                float us = app->ui->scale();
                bool inside = false;
                app->stats.click(sx / us, sy / us, static_cast<float>(sw) / us, static_cast<float>(sh) / us, &inside);
                if (inside) break;
            }
            if (app->settings.isOpen()) {
                int sw = 0, sh = 0;
                SDL_GetRenderOutputSize(app->renderer, &sw, &sh);
                float us = app->ui->scale();
                bool inside = false;
                for (auto& c : app->settings.click(sx / us, sy / us, *app->game, app->me, static_cast<float>(sw) / us, static_cast<float>(sh) / us, &inside))
                    submitCommand(*app, std::move(c));
                if (inside) break;
            }
            if (app->info.isOpen()) {
                bool inside = false;
                float us = app->ui->scale();
                if (auto a = app->info.click(sx / us, sy / us, *app->game, app->me, &inside)) {
                    s2::Game& game = *app->game;
                    const s2::Building* b = app->info.building() < game.buildings().size() ? &game.buildings()[app->info.building()] : nullptr;
                    switch (*a) {
                        case s2::InfoWindow::Action::Demolish:  // the game asks first
                            if (b) app->confirm.openDemolish(static_cast<s2::u16>(b - game.buildings().data()));
                            break;
                        case s2::InfoWindow::Action::NextPage: break;  // handled by the window
                        case s2::InfoWindow::Action::Help:
                            // The game's help text on the building type (DATA/ONLINE/HELPnnnn).
                            if (b) {
                                char path[40];
                                std::snprintf(path, sizeof path, "DATA/ONLINE/HELP%04d.ENG", b->type);
                                if (auto d = app->vfs->tryRead(path)) app->textFile.openHelp(ongameText(*app, 183), *d, 280);
                            }
                            break;
                        case s2::InfoWindow::Action::ReserveLess:
                        case s2::InfoWindow::Action::ReserveMore: {
                            const s2::Building& hq = app->game->buildings()[app->info.building()];
                            submitCommand(*app, s2::cmd::SetReserve{app->me, {hq.pos[0], hq.pos[1]}, app->info.reserveRank(),
                                                                  *a == s2::InfoWindow::Action::ReserveMore ? 1 : -1});
                            break;
                        }
                        case s2::InfoWindow::Action::ShipMode:
                            if (b) submitCommand(*app, s2::cmd::SetShipyardMode{app->me, {b->pos[0], b->pos[1]}, !b->shipMode});
                            break;
                        case s2::InfoWindow::Action::StoreItem:
                        case s2::InfoWindow::Action::StoreAll:
                            // The game's two switches: a click on an item turns the chosen
                            // setting on or off; select all sets it for the whole page.
                            if (b) {
                                const bool people = app->info.page() == 1;
                                const s2::u8 bit = app->info.storeSetting();
                                const int n = people ? s2::kJobTypes : s2::kWareTypes;
                                for (int i = 0; i < n; ++i) {
                                    if (*a == s2::InfoWindow::Action::StoreItem && i != app->info.storeItem()) continue;
                                    const s2::u8 now = people ? b->storePeople[static_cast<std::size_t>(i)] : b->storeWares[static_cast<std::size_t>(i)];
                                    const bool on = *a == s2::InfoWindow::Action::StoreItem ? !(now & bit) : app->info.storeAllOn();
                                    submitCommand(*app, s2::cmd::SetStorehouse{app->me, {b->pos[0], b->pos[1]}, people, i, static_cast<s2::u8>(on ? now | bit : now & ~bit)});
                                }
                            }
                            break;
                        case s2::InfoWindow::Action::GoTo:
                            if (b) {
                                int w = 0, h = 0;
                                SDL_GetRenderOutputSize(app->renderer, &w, &h);
                                jumpTo(*app, static_cast<float>(b->pos[0]), static_cast<float>(b->pos[1]), w, h);
                            }
                            break;
                        case s2::InfoWindow::Action::StoreOut:
                        case s2::InfoWindow::Action::StoreNot:
                        case s2::InfoWindow::Action::SelectAll: break;  // handled by the window
                        case s2::InfoWindow::Action::Production:
                            if (b) submitCommand(*app, s2::cmd::SetProduction{app->me, {b->pos[0], b->pos[1]}, !b->stopped});
                            break;
                        case s2::InfoWindow::Action::Expedition:
                            if (b) submitCommand(*app, s2::cmd::PrepareExpedition{app->me, {b->pos[0], b->pos[1]}});
                            break;
                    }
                }
                if (!inside) app->info.close();
                break;
            }
            if (app->action.isOpen()) {
                bool inside = false;
                float us = app->ui->scale();
                if (auto c = app->action.click(sx / us, sy / us, &inside)) submitCommand(*app, *c);
                switch (app->action.takeDisplay()) {
                    case s2::ActionWindow::Display::Observe: {
                        const s2::NodePos n = app->action.node();
                        // The free one of the two (the first when both are open).
                        const std::size_t k = !app->observes[0].isOpen() ? 0 : !app->observes[1].isOpen() ? 1 : 0;
                        app->observes[k].open({static_cast<float>(n.x), static_cast<float>(n.y)}, sx / us - 40, sy / us - 40);
                        break;
                    }
                    case s2::ActionWindow::Display::Names: app->showNames = app->showStatus = !app->showNames; break;
                    case s2::ActionWindow::Display::Home: {
                        int ow = 0, oh = 0;
                        SDL_GetRenderOutputSize(app->renderer, &ow, &oh);
                        for (const s2::Building& b : app->game->buildings())
                            if (b.used && b.player == app->me && b.type == s2::kBuildingHeadquarters) jumpTo(*app, static_cast<float>(b.pos[0]), static_cast<float>(b.pos[1]), ow, oh);
                        break;
                    }
                    case s2::ActionWindow::Display::BuildRoad:
                        app->roadPlan.emplace(app->game->world(), app->game->network(), app->me, app->action.node());
                        break;
                    case s2::ActionWindow::Display::BuildWaterWay:  // a road over the water, for boats
                        app->roadPlan.emplace(app->game->world(), app->game->network(), app->me, app->action.node(), s2::RoadType::Sea);
                        break;
                    case s2::ActionWindow::Display::FinishRoad:  // a flag at the end: the road is built
                        if (app->roadPlan && !app->roadPlan->empty()) {
                            const s2::RoadPlan& plan = *app->roadPlan;
                            submitCommand(*app, s2::cmd::BuildRoad{app->me, plan.start(), plan.end(), plan.type(), plan.steps()});
                        }
                        app->roadPlan.reset();
                        break;
                    case s2::ActionWindow::Display::StopRoad: app->roadPlan.reset(); break;
                    case s2::ActionWindow::Display::None: break;
                }
                if (!inside) app->action.close();
                break;
            }
            int w = 0, h = 0;
            SDL_GetRenderOutputSize(app->renderer, &w, &h);
            auto node = app->view->nodeAtScreen(sx, sy, w, h);
            if (!node) break;
            const int kPlayer = app->me;
            s2::Game& game = *app->game;
            const s2::RoadNetwork& net = game.network();
            if (app->roadPlan) {
                s2::RoadPlan& plan = *app->roadPlan;
                // A flag is drawn above its node: a click on the picture (the
                // node above it) counts as a click on the flag.
                const auto& planned = plan.nodes();
                const bool stepBack = planned.size() >= 2 && *node == planned[planned.size() - 2];  // the red arrow
                if (!net.flagAt(*node) && !stepBack)
                    for (s2::Dir d : {s2::Dir::SouthEast, s2::Dir::SouthWest}) {
                        const s2::NodePos below = game.world().neighbour(*node, d);
                        if (auto f = net.flagAt(below); f && net.flag(*f)->player == kPlayer && !(below == plan.end())) {
                            node = below;
                            break;
                        }
                    }
                // Clicking the end again opens the game's road-building buttons
                // (erect a flag there, stop building the road); at the start
                // flag too, before any step (the only way to stop without keys).
                if (*node == plan.end()) {
                    const float us = app->ui->scale();
                    app->action.openRoadEnd(game, kPlayer, *node, sx / us, sy / us);
                    break;
                }
                const bool finish = plan.extendTo(*node) && plan.endsOnFlag();
                if (finish) {
                    submitCommand(*app, s2::cmd::BuildRoad{kPlayer, plan.start(), plan.end(), plan.type(), plan.steps()});
                    app->roadPlan.reset();
                }
            } else if (SDL_GetModState() & SDL_KMOD_ALT) {
                submitCommand(*app, s2::cmd::Attack{kPlayer, *node, 10});  // an enemy building
            } else if (app->buildMode) {
                submitCommand(*app, s2::cmd::PlaceBuilding{kPlayer, *node, app->buildType});
            } else if (auto ship = [&]() -> int {
                           // No building there and one of the player's ships on the node or
                           // next to it (the game looks there, then west and round clockwise): the ship register at it.
                           if ((game.world().object(*node) & 0xC000) == s2::kObjectBuilding) return -1;
                           const auto& ships = game.ships();
                           static constexpr s2::Dir kRound[6] = {s2::Dir::West, s2::Dir::NorthWest, s2::Dir::NorthEast,
                                                                 s2::Dir::East, s2::Dir::SouthEast, s2::Dir::SouthWest};
                           for (int k = -1; k < 6; ++k) {
                               const s2::NodePos at = k < 0 ? *node : game.world().neighbour(*node, kRound[k]);
                               for (std::size_t i = 0; i < ships.size(); ++i)
                                   if (ships[i].used && ships[i].player == kPlayer && (ships[i].pos == at || (ships[i].sailing && ships[i].from == at)))
                                       return static_cast<int>(i);
                           }
                           return -1;
                       }();
                       ship >= 0) {
                app->shipList.openAt(ship);
            } else if ((game.world().object(*node) & 0xC000) == s2::kObjectBuilding &&
                       (game.world().object(*node) & 0x3FFF) < game.buildings().size() &&
                       game.buildings()[game.world().object(*node) & 0x3FFF].player == kPlayer) {
                // The player's own building: its window.
                float us = app->ui->scale();
                app->info.openBuilding(game.world().object(*node) & 0x3FFF, sx / us, sy / us);
            } else if ((game.world().object(*node) & 0xC000) == s2::kObjectBuilding) {
                float us = app->ui->scale();
                const s2::Building& b = game.buildings()[game.world().object(*node) & 0x3FFF];
                // An enemy's military building, headquarters or harbour in sight: the attack;
                // any other: the activity window (display options), as the game does.
                if (b.finished && game.world().seen(*node, kPlayer) &&
                    (s2::buildingType(b.type).military() || b.type == s2::kBuildingHeadquarters || b.type == 23))
                    app->action.openAttack(game, kPlayer, *node, sx / us, sy / us);
                else app->action.open(game, kPlayer, *node, sx / us, sy / us);
            } else {
                // Any other node (a flag too): the activity window.
                float us = app->ui->scale();
                app->action.open(game, kPlayer, *node, sx / us, sy / us);
            }
            break;
        }
        case SDL_EVENT_MOUSE_MOTION:
            if (app->start->screen() != s2::StartScreens::Screen::None) {
                int sw = 0, sh = 0;
                SDL_GetRenderOutputSize(app->renderer, &sw, &sh);
                const float us = app->ui->scale();
                app->start->drag(ev->motion.x * density / us, ev->motion.y * density / us, static_cast<float>(sw) / us, static_cast<float>(sh) / us);
            }
            if (app->action.isOpen()) app->action.hover(ev->motion.x * density / app->ui->scale(), ev->motion.y * density / app->ui->scale());
            // The second tap moving the window: no close.
            if (app->closeTap && (std::abs(ev->motion.x * density - app->pressX) > 6 * density || std::abs(ev->motion.y * density - app->pressY) > 6 * density))
                app->closeTap.reset();
            if (app->ui->dragging()) app->ui->dragTo(ev->motion.x * density / app->ui->scale(), ev->motion.y * density / app->ui->scale());
            else if (app->observeDragging >= 0) {
                s2::ObservationWindow& o = app->observes[static_cast<std::size_t>(app->observeDragging)];
                const float z = o.zoom() * density;
                SDL_FPoint c = o.center();
                c.x -= ev->motion.xrel * density / (z * s2::geom::kTriangleWidth);
                c.y -= ev->motion.yrel * density / (z * s2::geom::kTriangleHeight);
                o.setCenter(c), o.follow(0xFFFF);
            } else if (app->dragging) app->view->scrollBy(-ev->motion.xrel * density, -ev->motion.yrel * density);
            break;
        case SDL_EVENT_MOUSE_WHEEL: {
            // A trackpad's two-finger swipe (fractional or sideways amounts)
            // scrolls the map; a mouse wheel (whole steps) zooms. A swipe sends
            // whole amounts too now and then (and in its momentum), so events
            // shortly after a trackpad one belong to the same swipe.
            {
                const float s = app->ui->scale(), mx = ev->wheel.mouse_x * density / s, my = ev->wheel.mouse_y * density / s;
                int w = 0, h = 0;
                SDL_GetRenderOutputSize(app->renderer, &w, &h);
                const int lines = ev->wheel.y > 0 ? -3 : ev->wheel.y < 0 ? 3 : 0;
                if (app->textFile.scroll(lines, mx, my, static_cast<float>(w) / s, static_cast<float>(h) / s)) break;
            }
#if !defined(__APPLE__)
            // Elsewhere the wheel's steps come in fractions too (smooth and
            // high-resolution wheels, touchpads): up and down zoom, by whole
            // steps; sideways scrolls the map.
            if (ev->wheel.x != 0) app->view->scrollBy(-ev->wheel.x * 16 * density, 0);
            for (int k = 0; k < std::abs(ev->wheel.integer_y); ++k)
                app->view->zoomAt(ev->wheel.integer_y > 0 ? kZoomStep : 1 / kZoomStep, ev->wheel.mouse_x * density, ev->wheel.mouse_y * density);
            break;
#endif
            const std::uint64_t now = SDL_GetTicks();
            bool trackpad = ev->wheel.x != 0 || ev->wheel.y != std::floor(ev->wheel.y);
            if (!trackpad && now - app->lastSwipe < 400) trackpad = true;
            if (trackpad) app->lastSwipe = now;
            if (trackpad) {
                const float flip = ev->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
                app->view->scrollBy(-ev->wheel.x * flip * 16 * density, ev->wheel.y * flip * 16 * density);
            } else if (ev->wheel.y != 0) {
                app->view->zoomAt(ev->wheel.y > 0 ? kZoomStep : 1 / kZoomStep, ev->wheel.mouse_x * density, ev->wheel.mouse_y * density);
            }
            break;
        }
        // A short tap with two fingers shows or hides the houses' names (the
        // key C), or stops a road being laid out; with three their status (S).
        // On the start screens two fingers go back (Esc). The first finger's own tap is
        // cancelled as the second one comes.
        case SDL_EVENT_FINGER_DOWN:
            if (app->fingers++ == 0) app->tapFingers = 0, app->tapStart = SDL_GetTicks(), app->tapMoved = 0, app->tapPinched = false;
            app->tapFingers = std::max(app->tapFingers, app->fingers);
            if (app->fingers > 1) app->pressed = false;
            break;
        case SDL_EVENT_FINGER_MOTION:
            app->tapMoved += std::abs(ev->tfinger.dx) + std::abs(ev->tfinger.dy);
            break;
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            if (app->fingers > 0 && --app->fingers == 0 && ev->type == SDL_EVENT_FINGER_UP && !app->tapPinched &&
                app->tapMoved < 0.03f && SDL_GetTicks() - app->tapStart < 400 && !app->intro) {
                if (app->start->screen() != s2::StartScreens::Screen::None) {
                    // The start screens: two fingers go back as Esc does (out of the credits at once).
                    using Screen = s2::StartScreens::Screen;
                    const Screen sc = app->start->screen();
                    if (app->tapFingers != 2 || sc == Screen::Loading || sc == Screen::Title || sc == Screen::ChapterEnd) break;
                    if (app->saveLoad.isOpen()) app->saveLoad.close();
                    else if (app->start->screen() != s2::StartScreens::Screen::Main) app->start->show(s2::StartScreens::Screen::Main);
                    else if (app->game) app->start->show(s2::StartScreens::Screen::None);
                    break;
                }
                if (!app->game) break;
                if (app->tapFingers == 2 && app->roadPlan) {
                    app->roadPlan.reset();  // a road being laid out: stopped instead
                    app->action.close();
                } else if (app->tapFingers == 2) app->showNames = !app->showNames;
                else if (app->tapFingers == 3) app->showStatus = !app->showStatus;
            }
            break;
        case SDL_EVENT_PINCH_BEGIN: app->tapPinched = true; break;
        case SDL_EVENT_PINCH_UPDATE: {
            app->tapPinched = true;
            // Pinching on a trackpad zooms around the pointer.
            float mx = 0, my = 0;
            SDL_GetMouseState(&mx, &my);
            if (ev->pinch.scale > 0) app->view->zoomAt(ev->pinch.scale, mx * density, my * density);
            break;
        }
        default: break;
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void* appstate) {
    auto* app = static_cast<App*>(appstate);
    updateNetwork(*app);
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(app->renderer, &w, &h);
    if (app->editor) {
        SDL_SetRenderDrawColor(app->renderer, 0, 0, 0, 255);
        SDL_RenderClear(app->renderer);
        app->editor->update();
        app->editor->draw(w, h);
        if (app->screenshotPath) {
            const bool ok = saveScreenshot(app->renderer, *app->screenshotPath);
            return ok ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
        }
        SDL_RenderPresent(app->renderer);
        return SDL_APP_CONTINUE;
    }
    if (app->intro) {
        if (app->intro->draw(w, h)) {
            app->clock.stepsFor(SDL_GetTicks() * s2::StepClock::kClockHz / 1000);
            SDL_RenderPresent(app->renderer);
            return SDL_APP_CONTINUE;
        }
        endIntro(*app);
    }
    if (app->start->screen() == s2::StartScreens::Screen::Loading && SDL_GetTicks() >= app->loadingUntil && !app->screenshotPath)
        app->start->show(s2::StartScreens::Screen::None);
    if (app->start->screen() != s2::StartScreens::Screen::None) {
        // The start screens; the game (if any) waits.
        app->start->setCanContinue(canContinue(*app));
        app->start->draw(*app->ui, &app->texts, &app->names, static_cast<float>(w) / app->ui->scale(), static_cast<float>(h) / app->ui->scale());
        app->saveLoad.draw(*app->ui, &app->texts, static_cast<float>(w) / app->ui->scale(), static_cast<float>(h) / app->ui->scale());
        app->ui->drawTip();
        app->clock.stepsFor(SDL_GetTicks() * s2::StepClock::kClockHz / 1000);  // no catching up afterwards
        if (app->screenshotPath) {
            bool ok = saveScreenshot(app->renderer, *app->screenshotPath);
            return ok ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
        }
        SDL_RenderPresent(app->renderer);
        return SDL_APP_CONTINUE;
    }
    SDL_SetRenderDrawColor(app->renderer, 0, 0, 0, 255);
    SDL_RenderClear(app->renderer);
    app->ui->beginFrame();  // the windows drawn below register their title bars
    // Advance the simulation at the original speed (60 Hz clock, ~8 steps/s).
    int steps = app->clock.stepsFor(SDL_GetTicks() * s2::StepClock::kClockHz / 1000);
    s2::net::Lockstep* lockstep = lockstepOf(*app);
    // (A network game: the lockstep pauses everyone at the same step.)
    if (app->paused && !lockstep) steps = 0;  // the clock runs on, the game does not
    // A mission message stops the game until it is closed, as in the game.
    if (app->messages.isOpen() || app->game->missionMessagePending()) steps = 0;
    // Faster: each step runs the game `speed` times; above 5 times the game
    // takes one step a frame.
    const int speed = lockstep ? lockstep->speed() : app->speed;
    if (steps > 0 && speed > 5) steps = 1;
    steps *= speed;
    // A network game: behind the others (more turns waiting than the delay
    // holds back), this device catches up with a few more steps a frame.
    if (lockstep && lockstep->turnsReady() > lockstep->config().delay + 1)
        steps += std::min(8, 2 * (lockstep->turnsReady() - lockstep->config().delay - 1));
    if (steps > 0) app->played = true;
    for (int i = 0; i < steps; ++i) {
        if (app->netTestTicks > 0 && app->game->currentTick() >= static_cast<std::uint64_t>(app->netTestTicks)) break;
        if (lockstep && !lockstep->beginStep(*app->game)) break;  // waiting for the others' commands
        if (lockstep && app->netTestFlags && app->game->currentTick() % 40 == 7) {
            // A test: a flag near the headquarters, so commands travel.
            static std::mt19937 rng(static_cast<std::uint32_t>(app->me) * 77 + 1);
            for (const auto& hq : app->game->headquarters())
                if (hq.player == app->me)
                    submitCommand(*app, s2::cmd::PlaceFlag{app->me, app->game->world().wrap(hq.pos.x + static_cast<int>(rng() % 11) - 5, hq.pos.y + static_cast<int>(rng() % 11) - 5)});
        }
        for (s2::ComputerPlayer& c : app->computers) c.update(*app->game);
        app->game->tick();
        if (app->game->missionMessagePending()) break;  // shown before the game goes on
        if (app->sound && app->effectsOn) {
            const auto& v = app->view->visible();
            app->sound->ambient(v.trees, v.ducks, v.sheep, v.water, v.pigs);
            // What the game sounds while drawing: fire, a turning mill (one
            // time in four), a boat carrier's stroke.
            if (i == 0) {  // once a frame, also when the game runs faster
                if (v.fires) app->sound->play(46);
                if (v.mills && app->drawRng() % 4 == 0) app->sound->play(27);
                if (v.boats) app->sound->play(34);
                for (int k = 0; k < v.ships; ++k)
                    if (app->drawRng() % 30 == 0) app->sound->play(27);  // a ship creaks
            }
        }
    }
    if (app->net) app->net->poll();  // this frame's commands go out at once
    if (lockstep && app->netTestTicks > 0 && app->game->currentTick() >= static_cast<std::uint64_t>(app->netTestTicks) && !app->netTestDoneAt) {
        app->netTestDoneAt = SDL_GetTicks();
        std::fprintf(stderr, "network test: player %d at step %llu, hash %016llx, flags %zu\n", app->me,
                     static_cast<unsigned long long>(app->game->currentTick()), static_cast<unsigned long long>(app->game->stateHash()),
                     app->game->network().flagCount());
    }
    if (lockstep) {
        if (lockstep->waiting()) {
            if (!app->waitingSince) app->waitingSince = SDL_GetTicks();
        } else {
            app->waitingSince = 0;
        }
        // The games parted ways: every device keeps its game, to find the cause.
        if (lockstep->desync() && !app->desyncSaved) {
            app->desyncSaved = true;
            saveGameTo(*app, userFile("desync.s2s"));
            std::fprintf(stderr, "network game: the devices' games differ at turn %u; saved to %s\n", *lockstep->desync(), userFile("desync.s2s").c_str());
        }
    }
    if (app->cdImported.exchange(false)) {
        if (app->cdImport.joinable()) app->cdImport.join();
        if (loadCdPlayer(*app) && !app->preferMidi) playMusic(*app, app->cd.get(), 0);
    }
    if (app->music) app->music->update();
    // The autosave, every so many minutes of play (about 8 steps a second).
    if (app->autosaveMinutes > 0 && app->game && !app->game->over()) {
        const std::uint64_t now = app->game->currentTick(), period = static_cast<std::uint64_t>(app->autosaveMinutes) * 60 * 8;
        if (now < app->lastAutosave) app->lastAutosave = now;  // a game loaded meanwhile
        if (now - app->lastAutosave >= period) {
            app->lastAutosave = now;
            saveGameTo(*app, slotPath(10));
        }
    }
    // The minimap follows the fog of war, about twice a second.
    if (app->frame++ % 30 == 0) app->minimap->applyFog(app->game->world(), app->fogPlayer);  // land, buildings, roads and fog
    {
        // Sound effects of what is on screen.
        auto events = app->game->takeSoundEvents();
        if (app->sound && app->effectsOn) {
            // Only what is drawn on the screen: where the node is drawn, with its
            // altitude (on a mountain that is well above its row), as the game checks.
            for (const auto& e : events) {
                const SDL_FPoint p = app->view->screenOf(e.pos);
                if (p.x >= 0 && p.y >= 0 && p.x < static_cast<float>(w) && p.y < static_cast<float>(h)) app->sound->play(e.sound);
            }
        }
    }
    app->view->setRoadPlan(app->roadPlan ? &app->roadPlan->nodes() : nullptr);
    app->view->setQualityOverlay(app->buildMode || app->showSites ? app->me : -1);
    app->view->setStep(app->game->currentTick());
    drawObservation(*app, 0), drawObservation(*app, 1);
    app->view->draw(w, h, SDL_GetTicks());
    int nation = app->map.nation[static_cast<std::size_t>(app->me)] & 3;
    if (app->showNames || app->showStatus) drawHouseLabels(*app, w, h);
    app->ui->screenFrame(static_cast<float>(w) / app->ui->scale(), static_cast<float>(h) / app->ui->scale());  // the game's desktop
    {
        // The game's marks at the top right of the map (from (w - 44, 20),
        // 36 apart leftwards): the cheat (a red "!", IO.DAT iocon_057),
        // acceleration (a runner with a stopwatch, iocon_146) and the zoom (a
        // magnifier, iocon_018) while the view is doubled.
        constexpr int kMarkCheat = 75, kMarkFast = 164;
        const float us = app->ui->scale(), uw = static_cast<float>(w) / us;
        float x = uw - 44;
        if (app->cheat) app->ui->ioSprite(kMarkCheat, x, 20), x -= 36;
        if (app->speed > 1) app->ui->ioSprite(kMarkFast, x, 20), x -= 36;
        if (app->view->zoom() >= 1.5f * SDL_GetWindowPixelDensity(app->window)) app->ui->ioSprite(36, x, 20);
    }
    app->action.setScreen(static_cast<float>(w) / app->ui->scale(), static_cast<float>(h) / app->ui->scale() - app->menu.height());
    app->action.draw(*app->ui, nation, &app->names, &app->texts);
    app->info.draw(*app->ui, *app->game, app->me, nation, &app->names, &app->texts);
    app->menu.setTexts(&app->texts);
    {
        const float uw = static_cast<float>(w) / app->ui->scale(), uh = static_cast<float>(h) / app->ui->scale();
        std::array<int, 7> statLeaders{};
        for (int p = 0; p < 7; ++p) {
            int l = app->game->missionLeader(p);
            if (l < 0) l = app->leaders[static_cast<std::size_t>(p)];
            if (l < 0) l = 3 * (app->map.nation[static_cast<std::size_t>(p)] & 3) + p % 3;
            statLeaders[static_cast<std::size_t>(p)] = l;
        }
        app->stats.draw(*app->ui, *app->game, app->me, &app->texts, statLeaders, uw, uh);
        app->inventory.draw(*app->ui, *app->game, app->me, &app->texts, &app->names, uw, uh);
        app->buildingList.draw(*app->ui, *app->game, app->me, nation, &app->texts, &app->names, uw, uh);
        app->mainMenu.draw(*app->ui, &app->texts, uw, uh);
        app->options.draw(*app->ui, &app->texts, uw, uh);
        app->textFile.draw(*app->ui, uw, uh);
        app->observes[0].draw(*app->ui, &app->texts, app->observeTex[0]);
        app->observes[1].draw(*app->ui, &app->texts, app->observeTex[1]);
        if (app->musicWindow.isOpen()) {
            s2::MusicPlayer* player = app->musicWindow.cd() ? app->cd.get() : app->midi.get();
            const auto order = app->cd ? app->cd->order() : s2::MusicPlayer::Order::Next;
            app->musicWindow.setState(order == s2::MusicPlayer::Order::Repeat ? s2::MusicWindow::Order::Single
                                      : order == s2::MusicPlayer::Order::Next ? s2::MusicWindow::Order::Normal
                                                                              : s2::MusicWindow::Order::Random,
                                      player && player == app->music ? player->current() : -1);
            app->musicWindow.draw(*app->ui, &app->texts, uw, uh);
        }
        app->attackWin.draw(*app->ui, *app->game, app->me, &app->texts, uw, uh);
        app->shipList.draw(*app->ui, *app->game, app->me, nation, &app->texts, &app->names, uw, uh);
        // Notices (ONGAME.ENG 483 no ship site, 484 ship ready, 490/491 the
        // expedition is ready / has landed).
        // The game's letters go to the post (the pigeon on the bar), with the
        // game's sound (effect 60 for a building occupied or taken, else 64);
        // the newest shows for a moment at the top.
        std::vector<s2::Game::Notice> letters = app->game->takeNotices();
        {
            using N = s2::Game::Notice;
            const std::uint64_t now = app->game->currentTick();
            if (now < app->savedAt) app->savedAt = now;
            if (!app->reminded30 && now - app->savedAt >= 30 * 60 * 8) app->reminded30 = true, letters.push_back({app->me, N::NotSaved30, -1, {0, 0}});
            if (!app->reminded60 && now - app->savedAt >= 60 * 60 * 8) app->reminded60 = true, letters.push_back({app->me, N::NotSaved60, -1, {0, 0}});
        }
        for (const s2::Game::Notice& n : letters) {
            if (n.player != app->me) continue;
            using N = s2::Game::Notice;
            if (!app->post.add(n, app->game->currentTick())) continue;
            {
                // Also in the terminal, to follow a game afterwards.
                std::string t = s2::gameTextToUtf8(s2::PostWindow::text({n, 0}, &app->texts, &app->names));
                std::replace(t.begin(), t.end(), '@', ' ');
                const unsigned long long sec = app->game->currentTick() / 8;
                std::fprintf(stderr, "[%llu:%02llu:%02llu] letter %d at %d,%d: %s\n", sec / 3600, sec / 60 % 60, sec % 60, static_cast<int>(n.kind), n.pos.x,
                             n.pos.y, t.c_str());
            }
            if (app->sound && app->effectsOn) if (n.kind != N::NewBuildingType) app->sound->play(n.kind == N::MilitaryOccupied || n.kind == N::BuildingTaken ? 60 : 64);  // the game's table: a new building type is silent
            std::string t = s2::PostWindow::text({n, 0}, &app->texts, &app->names);
            std::replace(t.begin(), t.end(), '@', ' ');
            app->notice = t;
            app->noticeUntil = SDL_GetTicks() + 6000;
        }
        app->menu.setPost(static_cast<int>(app->post.size()), app->post.unread());
        app->post.draw(*app->ui, &app->texts, &app->names, nation, app->game->mission().active, uw, uh);
        if (!app->notice.empty() && SDL_GetTicks() < app->noticeUntil)
            app->ui->text((uw - app->ui->textWidth(app->notice)) / 2, 40, app->notice);
        if (s2::net::Lockstep* l = lockstepOf(*app)) {
            // A network game: whom it waits for (after a moment), or that it stopped.
            const bool polish = s2::polishEdition(&app->names);
            std::string line;
            if (l->desync()) {
                line = s2::portText(s2::PortText::Desync, polish, std::to_string(*l->desync() * static_cast<std::uint32_t>(l->config().turnSteps)));
            } else if (app->waitingSince && SDL_GetTicks() - app->waitingSince > 1500) {
                std::string who;
                const auto& slots = app->net->lobby().slots;
                for (std::size_t p = 0; p < 7; ++p) {
                    const bool waited = app->net->isHost() ? std::find(l->waitingFor().begin(), l->waitingFor().end(), static_cast<int>(p)) != l->waitingFor().end()
                                                          : slots[p].kind == s2::net::Slot::Host;
                    if (waited && static_cast<int>(p) != app->me) who += (who.empty() ? "" : ", ") + s2::utf8ToGameText(slots[p].name);
                }
                line = s2::portText(s2::PortText::WaitingFor, polish, who);
            }
            if (!line.empty()) app->ui->text((uw - app->ui->textWidth(line)) / 2, 56, line);
        }
        if (gamePaused(*app)) {
            // Paused: two bars at the top, in the game's yellow.
            const float us = app->ui->scale(), cx = static_cast<float>(w) / 2, y = 60 * us;
            SDL_SetRenderDrawColor(app->renderer, 252, 232, 0, 255);
            for (float dx : {-14.0f, 6.0f}) {
                const SDL_FRect r{cx + dx * us, y, 8 * us, 28 * us};
                SDL_RenderFillRect(app->renderer, &r);
            }
        }
        if (app->game->over() && !app->overNoted) {
            app->overNoted = true;
            if (app->continent >= 0 && app->game->winner() == 0) {
                // A continent conquered: kept; "End game" shows its picture (581, 582 with all of them).
                app->conquered[static_cast<std::size_t>(app->continent)] = true;
                saveWorld(*app);
                app->start->setWorld(app->conquered);
                app->continentWon = true;
            }
            app->gameOver.open(app->game->winner(), -1);
        }
        std::array<int, 7> overLeaders{};
        for (int p = 0; p < 7; ++p) {
            int l = app->game->missionLeader(p);
            if (l < 0) l = app->leaders[static_cast<std::size_t>(p)];
            if (l < 0) l = 3 * (app->map.nation[static_cast<std::size_t>(p)] & 3) + p % 3;  // as unlimited play picks them
            overLeaders[static_cast<std::size_t>(p)] = l;
        }
        app->gameOver.draw(*app->ui, *app->game, overLeaders, &app->texts, uw, uh);
        app->saveLoad.draw(*app->ui, &app->texts, uw, uh);
        std::array<int, 7> confirmNations{};
        for (std::size_t i = 0; i < 7; ++i) confirmNations[i] = app->map.nation[i] & 3;
        std::array<const s2::ItemArchive*, 4> confirmSprites{};
        for (std::size_t i = 0; i < 4 && i < app->nations.size(); ++i) confirmSprites[i] = &app->nations[i];
        app->confirm.draw(*app->ui, *app->game, confirmNations, confirmSprites, &app->landscape.palette, &app->names, &app->texts, uw, uh);
    }
    app->settings.draw(*app->ui, *app->game, app->me, nation, &app->names, &app->texts, static_cast<float>(w) / app->ui->scale(), static_cast<float>(h) / app->ui->scale());
    app->menu.draw(*app->ui, static_cast<float>(w) / app->ui->scale(), static_cast<float>(h) / app->ui->scale());
    for (auto& m : app->game->takeMissionMessages()) app->messages.push(m);
    app->messages.draw(*app->ui, app->missionTexts, &app->texts, static_cast<float>(w) / app->ui->scale(), static_cast<float>(h) / app->ui->scale());
    // A mission won opens up the next ones; when the player goes through the
    // gate (the winning message's Enter gate) the chapter ends, else the game
    // goes on, as in the game.
    if (app->game->mission().won && !app->wonNoted && !app->messages.isOpen()) {
        app->wonNoted = true;
        for (s2::u16 m : app->game->mission().unlocked)
            if (m < app->progress.open.size()) app->progress.open[m] = true;
        app->progress.save(userFile("campaign.dat"));
    }
    if (app->messages.takeEnd()) {
        // Through the gate: the chapter's end picture, then the main menu.
        openStartMenu(*app);
        if (app->currentMission >= 0 && app->currentMission < 10) app->start->showChapterEnd(app->currentMission);
    }
    app->campaign.draw(*app->ui, static_cast<float>(w) / app->ui->scale(), static_cast<float>(h) / app->ui->scale());
    if (app->showMinimap) {
        const float us = app->ui->scale();
        const bool touch = app->touch;
        const SDL_FRect f = app->mapMove.moved(mapWindowFrame(static_cast<float>(w) / us, static_cast<float>(h) / us, app->minimap->aspect(), touch));
        const std::string title = app->texts.strings.size() > 157 && app->texts.strings[157] ? *app->texts.strings[157] : "";
        app->ui->window(f, title, &app->mapMove);
        const SDL_FRect in = mapWindowInner(f, touch);
        app->minimap->draw({in.x * us, in.y * us, in.w * us, in.h * us}, app->view->viewInNodes(w, h));
        {
            // The view's marker, clipped to the map.
            const SDL_Rect clip{static_cast<int>(in.x * us), static_cast<int>(in.y * us), static_cast<int>(in.w * us), static_cast<int>(in.h * us)};
            SDL_SetRenderClipRect(app->renderer, &clip);
            const SDL_FPoint m = app->minimap->viewMark();
            app->ui->mapSprite(23, m.x / us, m.y / us);
            SDL_SetRenderClipRect(app->renderer, nullptr);
        }
        const s2::Minimap::Layers& l = app->minimap->layers();
        const bool on[4] = {l.territory, l.buildings, l.roads, l.zoom};
        for (int i = 0; i < 4; ++i) {
            app->ui->button(mapWindowButton(f, i), 4, on[i]);
            // io067..io069 and io090 (the game gives them no tooltips)
            app->ui->ioIcon(i < 3 ? 85 + i : 108, mapWindowButton(f, i));
        }
        for (int i = 0; touch && i < kTouchButtons; ++i) {
            const bool down = (i == 0 && gamePaused(*app)) || (i == 1 && app->speed > 1);
            app->ui->button(mapWindowTouchButton(f, i), 4, down);
            app->ui->ioIcon(kTouchIcons[i], mapWindowTouchButton(f, i));
        }
    }
    {
        const float us = app->ui->scale();
        app->helpLine.draw(*app->ui, &app->texts, app->ui->currentTip(), static_cast<float>(w) / us, static_cast<float>(h) / us);
    }
    app->ui->drawTip();
    if (app->screenshotPath) {
        bool ok = saveScreenshot(app->renderer, *app->screenshotPath);
        if (!ok) std::fprintf(stderr, "screenshot failed: %s\n", SDL_GetError());
        return ok ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
    }
    if (app->netTestDoneAt) {
        // A network test at its end: the picture, then a moment for the others to finish.
        if (!app->netTestShot.empty()) saveScreenshot(app->renderer, app->netTestShot), app->netTestShot.clear();
        if (SDL_GetTicks() - app->netTestDoneAt > 3000) return SDL_APP_SUCCESS;
    }
    SDL_RenderPresent(app->renderer);
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* appstate, SDL_AppResult) {
    auto* app = static_cast<App*>(appstate);
    if (!app) return;
    if (app->cdImport.joinable()) app->cdImport.join();  // an unfinished import is done again next time
    app->minimap.reset();
    app->view.reset();
    if (app->renderer) SDL_DestroyRenderer(app->renderer);
    if (app->window) SDL_DestroyWindow(app->window);
    delete app;
}
