// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/editor_screen.h"

#include "core/text_encoding.h"
#include "formats/archive.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>

namespace s2 {

namespace {

// The toolbar (the editor's 561 x 40 picture along the bottom, with 37 x 34
// buttons): the tools from the middle − 237; the building-quality display,
// the overview, a new world and the options from the middle + 91.
constexpr float kButtonW = 37, kButtonH = 34, kBarW = 561, kBarH = 40;
struct ToolButton {
    EditMap::Mode mode;
    int icon;  // iocon number (EDITIO)
    int tip;   // text
};
constexpr ToolButton kTools[7] = {
    {EditMap::Mode::Height, 349, 9},     {EditMap::Mode::Terrain, 348, 8},  {EditMap::Mode::Trees, 346, 37},
    {EditMap::Mode::Resources, 347, 38}, {EditMap::Mode::Objects, 351, 53}, {EditMap::Mode::Animals, 352, 55},
    {EditMap::Mode::Headquarters, 350, 51}};
enum Right { kQuality, kOverview, kNewWorld, kOptions };
constexpr int kRightIcons[4] = {65, 32, 353, 355};
constexpr int kRightTips[4] = {57, 10, 54, 61};

// Button backgrounds (EDITIO back_00..11, in lit / normal pairs): grey
// stone, red, green stone.
constexpr int kBackGrey = 0, kBackRed = 2, kBackGreen = 6;
// EDITBOB pictures: the cursors and the start positions' flags.
constexpr int kBobErase = 1, kBobTree = 2, kBobRaise = 3, kBobLower = 4, kBobTerrain = 5, kBobObject = 6, kBobPosition = 7,
              kBobDefault = 8, kBobResource = 9, kBobAnimal = 10, kBobFlag = 11;
// The choice windows' pictures (EDITIO iocon numbers): terrain from a base
// per landscape, trees from the tree table, landscape objects, resources, animals.
constexpr int kTerrainIconBase[3] = {251, 271, 201};
constexpr int kTreeIcons[3][11] = {{306, 305, 308, 302, 303, 300, 307, 304, 320, 321, 309}, {310, 303, 307, -1}, {306, 300, 304, 320, -1}};
constexpr int kTreeRows[3] = {3, 1, 2};
constexpr int kObjectIcons[3][9] = {{360, 361, 362, 363, 364, 365, 366, 367, 368}, {360, 361, 362, 369, 364, 365, 366, 367, 368},
                                    {380, 381, 382, 383, 384, 385}};
constexpr int kResourceIconBase = 330, kAnimalIconBase = 391, kGoToIcon = 341;
// The tool's rate while the button is held (frames of the original).
constexpr Uint64 kToolPeriodMs = 40;
constexpr int kListRows = 13;  // the file windows' list

SDL_FRect toolRect(float sw, float sh, int i) {
    const float x = i < 7 ? sw / 2 - 237 + kButtonW * static_cast<float>(i) : sw / 2 + 91 + kButtonW * static_cast<float>(i - 7);
    return {x, sh - kBarH + 4, kButtonW, kButtonH};
}

bool inside(SDL_FRect r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

std::string withNumbers(const std::string& t, int a, int b = 0) {
    char buf[200];
    std::snprintf(buf, sizeof buf, t.c_str(), a, b);
    return buf;
}

// What the elements of the windows do.
enum Id {
    kNoAction, kChoice0 = 100, kPlayer0 = 200, kGoTo0 = 300, kPlayersLess = 400, kPlayersMore, kWidthLess, kWidthMore, kHeightLess,
    kHeightMore, kLandscapeNext, kTerrainLess, kTerrainMore, kCreate, kTitleField, kAuthorField, kLoad, kSave, kTest, kPicture,
    kLeave, kListUp, kListDown, kLeaveYes, kLeaveNo, kPictureField, kScaleLess, kScaleMore, kPictureSave, kNameField, kFileOk,
    kFileCancel, kFile0 = 500, kMap = 900
};

EditMap::Mode modeOf(int window) {
    static constexpr EditMap::Mode kModes[6] = {EditMap::Mode::Terrain, EditMap::Mode::Trees, EditMap::Mode::Resources,
                                                EditMap::Mode::Objects, EditMap::Mode::Animals, EditMap::Mode::Headquarters};
    return kModes[window];
}

}  // namespace

struct EditorScreen::Layout {
    enum class Kind { Label, Small, Button, Field, Icon, List, Colour };
    struct Item {
        Kind kind;
        SDL_FRect r;
        std::string text;
        int id = kNoAction;
        bool pressed = false, disabled = false;
        int icon = -1;  // an EDITIO picture (iocon number; negative: on a button); a list's first row; a colour
        int back = kBackGreen;
    };
    SDL_FRect frame{};
    int title = 0;
    std::vector<Item> items;
};

EditorScreen::EditorScreen(SDL_Renderer* renderer, Ui& ui, const Vfs& vfs, fs::path worlds, float mapZoom)
    : renderer_(renderer), gameUi_(ui), vfs_(vfs), worlds_(std::move(worlds)), mapZoom_(mapZoom) {
    if (auto t = vfs.tryRead("DATA/TXT3/ONGAME.ENG")) texts_ = parseTextArchive(*t);
    assets_.resource = parseIdxDat(vfs.read("DATA/EDITRES.IDX"), vfs.read("DATA/EDITRES.DAT"));
    assets_.io = parseIdxDat(vfs.read("DATA/IO/EDITIO.IDX"), vfs.read("DATA/IO/EDITIO.DAT"));
    for (std::size_t i = 0; i < assets_.resource.size(); ++i)
        if (const Palette* p = assets_.resource.palette(i)) {
            assets_.palette = *p;
            break;
        }
    makeUi();
    if (auto b = vfs.tryRead("DATA/EDITBOB.LST")) {
        bobs_ = parseLst(*b);
        for (std::size_t i = 0; i < bobs_.size(); ++i)
            if (const Palette* p = bobs_.palette(i)) {
                bobsPalette_ = *p;
                break;
            }
    }
    choices_[static_cast<std::size_t>(EditMap::Mode::Terrain)] = 9;  // a meadow
}

EditorScreen::~EditorScreen() {
    if (cursor_) SDL_DestroyCursor(cursor_);
}

void EditorScreen::makeUi() {
    ui_ = std::make_unique<Ui>(renderer_, assets_);
    ui_->setTitleFont(Ui::FontSize::Small);
    ui_->setScale(gameUi_.scale());
    // The editor's own pointer, the yellow arrow (EDITRES handa).
    if (SDL_Cursor* c = ui_->createCursor(static_cast<int>(gameUi_.scale() + 0.5f))) {
        SDL_SetCursor(c);
        if (cursor_) SDL_DestroyCursor(cursor_);
        cursor_ = c;
    }
}

std::string EditorScreen::text(int id) const {
    return id >= 0 && static_cast<std::size_t>(id) < texts_.strings.size() && texts_.strings[static_cast<std::size_t>(id)]
               ? *texts_.strings[static_cast<std::size_t>(id)]
               : std::string();
}

std::string& EditorScreen::field(int which) {
    return which == 0 ? map_->file().title : which == 1 ? map_->file().author : which == 2 ? pictureName_ : name_;
}

void EditorScreen::start() {
    // As the editor starts: 96 x 96, all water at height 10.
    setMap(EditMap::newWorld(96, 96, 0, 14, text(58), text(43)));
    name_ = "noname";
}

void EditorScreen::setMap(EditMap map) {
    const bool sameSize = map_ && map_->width() == map.width() && map_->height() == map.height();
    map_ = std::make_unique<EditMap>(std::move(map));
    if (loadedLandscape_ != map_->file().landscape || !sameSize) {
        view_.reset();
        if (loadedLandscape_ != map_->file().landscape) {
            landscape_ = loadLandscape(vfs_, map_->file().landscape);
            nations_ = loadNationSprites(vfs_, map_->file().landscape);
            loadedLandscape_ = map_->file().landscape;
            // One palette for the whole screen, as on the editor's VGA: the landscape's.
            assets_.palette = landscape_.palette;
            makeUi();
        }
    }
    refresh();
    if (!view_) {
        NationSprites ns;
        for (std::size_t i = 0; i < ns.archives.size(); ++i) ns.archives[i] = &nations_[i];
        view_ = std::make_unique<MapView>(renderer_, world_, landscape_, nullptr, ns);
        view_->setViewer(-1);
        view_->setZoom(mapZoom_);
        view_->setQualityOverlay(showQuality_ ? 7 : -1);
        int w = 0, h = 0;
        SDL_GetRenderOutputSize(renderer_, &w, &h);
        view_->centerScreenOn(static_cast<float>(map_->width()) / 2, static_cast<float>(map_->height()) / 2, w, h);
    }
    for (EditMap::Mode m : {EditMap::Mode::Terrain, EditMap::Mode::Trees, EditMap::Mode::Objects}) {
        int& c = choices_[static_cast<std::size_t>(m)];
        c = std::min(c, choiceCount(m) - 1);
    }
    brush_.choice = choices_[static_cast<std::size_t>(brush_.mode)];
}

void EditorScreen::refresh() {
    // The view's world: the map's layers (the start positions' markers are
    // taken out of the objects; they are drawn as the editor's flags).
    world_ = World(map_->file());
    minimap_.reset();
}

bool EditorScreen::load(const fs::path& file) {
    try {
        std::ifstream in(file, std::ios::binary);
        Bytes data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        EditMap m(parseMap(data));
        m.computeShading();  // as the editor does on loading
        setMap(std::move(m));
        name_ = file.stem().string();
        return true;
    } catch (const std::exception& e) {
        notice_ = e.what(), noticeUntil_ = SDL_GetTicks() + 4000;
        return false;
    }
}

bool EditorScreen::save(const std::string& name) {
    if (name.empty()) return false;
    std::error_code ec;
    fs::create_directories(worlds_, ec);
    // As the editor saves: the world test's result in the header, then what it computes.
    map_->file().unknown84 = map_->testFailed() ? 1 : 0;
    map_->makeMap();
    const Bytes data = writeMap(map_->file());
    const fs::path file = worlds_ / (name + ".swd");
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    refresh();
    name_ = name;
    notice_ = (out ? text(47) + ": " : std::string("! ")) + file.filename().string();
    noticeUntil_ = SDL_GetTicks() + 3000;
    return static_cast<bool>(out);
}

bool EditorScreen::savePicture() {
    if (pictureName_.empty() || !view_) return false;
    // The whole map drawn at 1/scale into a picture of its own.
    const int pw = map_->width() * 56 / pictureScale_, ph = map_->height() * 28 / pictureScale_;
    SDL_Texture* target = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, pw, ph);
    if (!target) return false;
    const SDL_FPoint cam = view_->camera();
    const float zoom = view_->zoom();
    view_->setQualityOverlay(-1);
    SDL_Texture* old = SDL_GetRenderTarget(renderer_);
    SDL_SetRenderTarget(renderer_, target);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    view_->setZoom(1.0f / static_cast<float>(pictureScale_));
    view_->setCamera({0, 0});
    view_->draw(pw, ph, SDL_GetTicks());
    SDL_Surface* s = SDL_RenderReadPixels(renderer_, nullptr);
    SDL_SetRenderTarget(renderer_, old);
    SDL_DestroyTexture(target);
    view_->setZoom(zoom);
    view_->setCamera(cam);
    view_->setQualityOverlay(showQuality_ ? 7 : -1);
    if (!s) return false;
    std::error_code ec;
    fs::create_directories(worlds_, ec);
    const fs::path file = worlds_ / (pictureName_ + ".bmp");
    const bool ok = SDL_SaveBMP(s, file.string().c_str());
    SDL_DestroySurface(s);
    notice_ = (ok ? text(66) + ": " : std::string("! ")) + file.filename().string();
    noticeUntil_ = SDL_GetTicks() + 3000;
    return ok;
}

void EditorScreen::showWindow(const std::string& names) {
    std::size_t from = 0;
    while (from <= names.size()) {
        std::size_t to = names.find(',', from);
        if (to == std::string::npos) to = names.size();
        const std::string n = names.substr(from, to - from);
        static const std::pair<const char*, Window> kNames[] = {
            {"terrain", Window::Terrain}, {"trees", Window::Trees},         {"resources", Window::Resources}, {"objects", Window::Objects},
            {"animals", Window::Animals}, {"positions", Window::Positions}, {"new", Window::NewWorld},        {"options", Window::Options},
            {"load", Window::Load},       {"save", Window::Save},           {"test", Window::Test},          {"overview", Window::Overview},
            {"leave", Window::Leave},     {"picture", Window::Picture}};
        for (const auto& [name, w] : kNames)
            if (n == name) openWindow(w);
        if (n == "save-picture") savePicture();
        from = to + 1;
    }
}

void EditorScreen::setMode(EditMap::Mode m) {
    brush_.mode = m;
    brush_.choice = choices_[static_cast<std::size_t>(m)];
    switch (m) {
        case EditMap::Mode::Terrain: openWindow(Window::Terrain); break;
        case EditMap::Mode::Trees: openWindow(Window::Trees); break;
        case EditMap::Mode::Resources: openWindow(Window::Resources); break;
        case EditMap::Mode::Objects: openWindow(Window::Objects); break;
        case EditMap::Mode::Animals: openWindow(Window::Animals); break;
        case EditMap::Mode::Headquarters: openWindow(Window::Positions); break;
        default: break;
    }
}

bool EditorScreen::isOpen(Window w) const { return std::find(open_.begin(), open_.end(), w) != open_.end(); }

void EditorScreen::openWindow(Window w) {
    closeWindow(w);
    open_.push_back(w);
    if (w == Window::Load || w == Window::Save) listWorlds(w == Window::Save);
    if (w == Window::Test) testLines_ = map_->test(), listFirst_ = 0;
    if (w == Window::NewWorld) newW_ = map_->width(), newH_ = map_->height(), newLandscape_ = map_->file().landscape;
}

void EditorScreen::closeWindow(Window w) {
    open_.erase(std::remove(open_.begin(), open_.end(), w), open_.end());
    if ((w == Window::Options && (editing_ == 0 || editing_ == 1)) || (w == Window::Picture && editing_ == 2) ||
        ((w == Window::Load || w == Window::Save) && editing_ == 3))
        editing_ = -1;
}

int EditorScreen::choiceCount(EditMap::Mode m) const {
    const int l = map_ ? map_->file().landscape : 0;
    switch (m) {
        case EditMap::Mode::Terrain: return EditMap::terrainChoices(l);
        case EditMap::Mode::Trees: return EditMap::treeChoices(l);
        case EditMap::Mode::Objects: return EditMap::objectChoices(l);
        case EditMap::Mode::Resources: return 4;
        case EditMap::Mode::Animals: return 6;
        default: return 0;
    }
}

std::string EditorScreen::choiceName(EditMap::Mode m, int i) const {
    const int l = map_ ? map_->file().landscape : 0;
    switch (m) {
        case EditMap::Mode::Terrain: return text(80 + 17 * l + i);
        case EditMap::Mode::Trees: return text(131 + 11 * l + i);
        case EditMap::Mode::Objects: return text(164 + 9 * l + i);
        case EditMap::Mode::Resources: return text(197 + i);
        case EditMap::Mode::Animals: return text(191 + i);
        default: return {};
    }
}

void EditorScreen::listWorlds(bool ownOnly) {
    worldFiles_.clear();
    listFirst_ = 0, listChosen_ = -1;
    std::error_code ec;
    auto add = [&](const fs::path& dir) {
        std::vector<fs::path> found;
        for (const auto& e : fs::directory_iterator(dir, ec)) {
            std::string ext = e.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ext == ".swd") found.push_back(e.path());
        }
        std::sort(found.begin(), found.end());
        worldFiles_.insert(worldFiles_.end(), found.begin(), found.end());
    };
    add(worlds_);  // the ones saved here first
    if (!ownOnly)
        if (auto dir = vfs_.resolve("WORLDS")) add(*dir);
}

std::optional<NodePos> EditorScreen::nodeUnderPointer() const {
    float mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    SDL_Window* w = SDL_GetRenderWindow(renderer_);
    const float d = w ? SDL_GetWindowPixelDensity(w) : 1.0f;
    return view_ ? view_->nodeAtScreen(mx * d, my * d, screenW_, screenH_) : std::nullopt;
}

// ---- The windows: each one's layout, used to draw it and to click it ----

EditorScreen::Layout EditorScreen::layout(Window win, float sw, float sh) const {
    using Kind = Layout::Kind;
    Layout l;
    std::vector<Layout::Item> items;
    auto add = [&](Kind k, float x, float y, float w, float h, std::string t, int id = kNoAction, bool pressed = false, bool disabled = false,
                   int back = kBackGreen) {
        items.push_back({k, {x, y, w, h}, std::move(t), id, pressed, disabled, -1, back});
    };
    auto icon = [&](float x, float y, int number, int id, bool chosen) {
        items.push_back({Kind::Icon, {x, y, 32, 32}, {}, id, chosen, false, number, kBackGreen});
    };
    float w = 100, h = 100;
    std::optional<SDL_FPoint> at;  // the editor's own place for the window (else centred)
    const int land = std::clamp(map_->file().landscape, 0, 2);
    const MapFile& m = map_->file();
    switch (win) {
        case Window::Terrain:
        case Window::Trees:
        case Window::Resources:
        case Window::Objects:
        case Window::Animals: {
            // A grid of 32 x 32 pictures, 34 apart, the chosen one framed, and its name below.
            const EditMap::Mode mode = modeOf(static_cast<int>(win));
            const int n = choiceCount(mode), chosen = choices_[static_cast<std::size_t>(mode)];
            int perRow = 6;
            float labelX = 5, labelW = -10;
            switch (win) {
                case Window::Terrain: at = SDL_FPoint{0, 0}, w = 219, h = 157, l.title = 8; break;
                case Window::Trees:
                    at = SDL_FPoint{225, 0}, w = 151, h = 34.0f * static_cast<float>(kTreeRows[land]) + 55, perRow = 4, labelX = 0, labelW = 0, l.title = 37;
                    break;
                case Window::Objects: at = SDL_FPoint{386, 0}, w = 117, h = 157, perRow = 3, l.title = 53; break;
                case Window::Resources: at = SDL_FPoint{513, 110}, w = 151, h = 89, perRow = 4, l.title = 38; break;
                default: at = SDL_FPoint{513, 0}, w = 117, h = 123, perRow = 3, labelX = 0, labelW = 0, l.title = 55; break;
            }
            for (int i = 0; i < n; ++i) {
                int number = -1;
                switch (win) {
                    case Window::Terrain: number = kTerrainIconBase[land] + i; break;
                    case Window::Trees: number = kTreeIcons[land][i]; break;
                    case Window::Objects: number = kObjectIcons[land][i]; break;
                    case Window::Resources: number = kResourceIconBase + i; break;
                    default: number = kAnimalIconBase + i; break;
                }
                icon(8 + 34.0f * static_cast<float>(i % perRow), 23 + 34.0f * static_cast<float>(i / perRow), number, kChoice0 + i, i == chosen);
            }
            add(Kind::Label, labelX, h - 28, w + labelW, 15, choiceName(mode, chosen));
            break;
        }
        case Window::Positions:
            // The editor's: per player its colour, its name (framed when
            // chosen) and a button to go to it; the maximum below.
            at = SDL_FPoint{0, 142}, w = 160, h = 222, l.title = 49;
            add(Kind::Label, 10, 20, 140, 20, text(51));
            for (int i = 0; i < 7; ++i) {
                const auto k = static_cast<std::size_t>(i);
                const bool active = i < m.players;
                const float y = 44 + 20.0f * static_cast<float>(i);
                items.push_back({Kind::Colour, {10, y, 20, 20}, {}, kNoAction, false, false, active ? 128 + 4 * i + 1 : -1, kBackGreen});
                add(Kind::Label, 35, y, 75, 20, text(48) + " " + std::to_string(i + 1), kPlayer0 + i, active && i == brush_.choice, !active);
                items.push_back({Kind::Icon, {120, y, 28, 20}, {}, kGoTo0 + i, false, m.hqX[k] == 0xFFFF, -kGoToIcon, kBackGreen});
            }
            add(Kind::Label, 6, h - 32, 70, 20, text(52));
            add(Kind::Button, 80, h - 32, 20, 20, "-", kPlayersLess);
            add(Kind::Label, 100, h - 32, 30, 20, std::to_string(m.players));
            add(Kind::Button, 130, h - 32, 20, 20, "+", kPlayersMore);
            break;
        case Window::NewWorld:
            // The editor's, centred: width and height (−, value, +), landscape, ground, create.
            w = 142, h = 244, l.title = 54;
            add(Kind::Small, 10, 28, 120, 10, text(30));
            add(Kind::Button, 10, 38, 30, 20, "-", kWidthLess);
            add(Kind::Label, 40, 38, 60, 20, std::to_string(newW_));
            add(Kind::Button, 100, 38, 30, 20, "+", kWidthMore);
            add(Kind::Small, 10, 68, 120, 10, text(31));
            add(Kind::Button, 10, 78, 30, 20, "-", kHeightLess);
            add(Kind::Label, 40, 78, 60, 20, std::to_string(newH_));
            add(Kind::Button, 100, 78, 30, 20, "+", kHeightMore);
            add(Kind::Small, 10, 108, 120, 10, text(32));
            add(Kind::Button, 10, 118, 120, 20, text(33 + newLandscape_), kLandscapeNext, false, false, kBackGrey);
            add(Kind::Small, 20, 148, 100, 10, text(57));
            add(Kind::Button, 10, 163, 30, 20, "-", kTerrainLess);
            icon(54, 158, kTerrainIconBase[std::clamp(newLandscape_, 0, 2)] + newTerrain_, kNoAction, false);
            add(Kind::Button, 100, 163, 30, 20, "+", kTerrainMore);
            add(Kind::Button, 10, 198, 120, 30, text(2), kCreate);
            break;
        case Window::Options:
            // The editor's options.
            w = 160, h = 291, l.title = 61;
            add(Kind::Small, 10, 25, 140, 9, text(56));
            add(Kind::Field, 10, 36, 140, 19, m.title + (editing_ == 0 ? "_" : ""), kTitleField, editing_ == 0);
            add(Kind::Small, 10, 65, 140, 9, text(59));
            add(Kind::Field, 10, 76, 140, 19, m.author + (editing_ == 1 ? "_" : ""), kAuthorField, editing_ == 1);
            add(Kind::Button, 10, 116, 140, 22, text(16), kLoad);
            add(Kind::Button, 10, 146, 140, 22, text(17), kSave);
            add(Kind::Button, 10, 176, 140, 22, text(60), kTest);
            add(Kind::Button, 10, 206, 140, 22, text(65), kPicture);
            add(Kind::Button, 10, 247, 140, 22, text(72), kLeave);
            break;
        case Window::Load:
        case Window::Save:
            // The editor's file window: the name, the list with its scroll
            // buttons, and load (or save) and cancel.
            w = 203, h = 240, l.title = win == Window::Load ? 44 : 45;
            add(Kind::Field, 9, 23, 95, 16, name_ + (editing_ == 3 ? "_" : ""), kNameField, editing_ == 3);
            items.push_back({Kind::List, {9, 42, 77, 174}, {}, kFile0, false, false, listFirst_, kBackGreen});
            add(Kind::Button, 89, 42, 15, 15, "", kListUp, false, false, kBackGrey);
            add(Kind::Button, 89, 201, 15, 15, "", kListDown, false, false, kBackGrey);
            add(Kind::Button, 109, 151, 82, 30, text(win == Window::Load ? 46 : 47), kFileOk, false, false, kBackGrey);
            add(Kind::Button, 109, 184, 82, 30, text(18), kFileCancel, false, false, kBackRed);
            break;
        case Window::Test: {
            // The editor's log: its lines on grey stone, scrolled with the two buttons beside.
            at = SDL_FPoint{100, 100}, w = 420, h = 180, l.title = 71;
            items.push_back({Kind::Field, {4, 20, 370, 149}, {}, kNoAction, false, false, -1, kBackGrey});
            std::vector<std::string> lines;
            for (const EditMap::TestLine& t : testLines_) {
                lines.push_back(withNumbers(text(t.text), t.a, t.b));
                if (t.text == 78) {
                    char buf[200];
                    const auto& p = t.percent;
                    std::snprintf(buf, sizeof buf, "%s:%d%% %s:%d%% %s:%d%% %s:%d%%", text(197).c_str(), p[0], text(198).c_str(), p[1],
                                  text(199).c_str(), p[2], text(200).c_str(), p[3]);
                    lines.push_back(buf);
                }
            }
            for (std::size_t i = static_cast<std::size_t>(std::max(0, listFirst_)); i < lines.size() && i < static_cast<std::size_t>(listFirst_) + 12; ++i)
                add(Kind::Label, 6, 21 + 11.0f * static_cast<float>(i - static_cast<std::size_t>(listFirst_)), 366, 11, lines[i]);
            add(Kind::Button, 378, 23, 28, 28, "", kListUp, false, false, 4);
            add(Kind::Button, 378, 56, 28, 28, "", kListDown, false, false, 4);
            break;
        }
        case Window::Overview:
            // The whole map, small; a click goes there.
            w = 110, h = 130, l.title = 10;
            add(Kind::Label, 9, 22, 92, 98, "", kMap);
            break;
        case Window::Leave:
            // "Leave?" with the editor's tick and cross.
            w = 140, h = 80, l.title = 72;
            add(Kind::Label, 10, 24, 120, 14, text(26));
            add(Kind::Button, 20, 44, 40, 26, "", kLeaveYes);
            add(Kind::Button, 80, 44, 40, 26, "", kLeaveNo);
            break;
        case Window::Picture: {
            // The picture's name, its scale and size, and save.
            w = 200, h = 150, l.title = 64;
            const int pw = map_->width() * 56 / pictureScale_, ph = map_->height() * 28 / pictureScale_;
            add(Kind::Small, 10, 24, 180, 9, text(70));
            add(Kind::Field, 10, 34, 180, 19, pictureName_ + (editing_ == 2 ? "_" : ""), kPictureField, editing_ == 2);
            add(Kind::Button, 10, 60, 30, 20, "-", kScaleLess);
            add(Kind::Label, 40, 60, 120, 20, text(67) + " 1:" + std::to_string(pictureScale_));
            add(Kind::Button, 160, 60, 30, 20, "+", kScaleMore);
            add(Kind::Label, 10, 84, 180, 14, std::to_string(pw) + " x " + std::to_string(ph));
            add(Kind::Label, 10, 98, 180, 14, text(63) + " " + std::to_string(pw * ph * 3 / 1024) + " " + text(68));
            add(Kind::Button, 10, 118, 180, 22, text(66), kPictureSave);
            break;
        }
    }
    l.frame = moves_[static_cast<std::size_t>(win)].moved(at ? SDL_FRect{at->x, at->y, w, h}
                                                             : SDL_FRect{(sw - w) / 2, std::max(8.0f, (sh - kBarH - h) / 2), w, h});
    for (auto& it : items) it.r.x += l.frame.x, it.r.y += l.frame.y;
    l.items = std::move(items);
    return l;
}

bool EditorScreen::clickWindow(Window win, const Layout& l, float ux, float uy) {
    const MapFile& m = map_->file();
    for (const Layout::Item& it : l.items) {
        if (it.id == kNoAction || it.disabled || !inside(it.r, ux, uy)) continue;
        const int id = it.id;
        if (it.kind == Layout::Kind::List) {
            const int i = listFirst_ + static_cast<int>((uy - it.r.y) / (it.r.h / kListRows));
            if (i < static_cast<int>(worldFiles_.size())) {
                listChosen_ = i;
                name_ = worldFiles_[static_cast<std::size_t>(i)].stem().string();
            }
            return true;
        }
        if (id >= kChoice0 && id < kPlayer0) {
            const EditMap::Mode mode = modeOf(static_cast<int>(win));
            choices_[static_cast<std::size_t>(mode)] = id - kChoice0;
            brush_.mode = mode, brush_.choice = id - kChoice0;
        } else if (id >= kPlayer0 && id < kGoTo0) {
            brush_.mode = EditMap::Mode::Headquarters;
            brush_.choice = choices_[static_cast<std::size_t>(EditMap::Mode::Headquarters)] = id - kPlayer0;
        } else if (id >= kGoTo0 && id < kPlayersLess) {
            const auto k = static_cast<std::size_t>(id - kGoTo0);
            view_->centerScreenOn(static_cast<float>(m.hqX[k]), static_cast<float>(m.hqY[k]), screenW_, screenH_);
        } else if (id == kPlayersLess || id == kPlayersMore) {
            map_->setPlayers(m.players + (id == kPlayersLess ? -1 : 1));
            int& c = choices_[static_cast<std::size_t>(EditMap::Mode::Headquarters)];
            c = std::min(c, map_->file().players - 1);
            if (brush_.mode == EditMap::Mode::Headquarters) brush_.choice = c;
            refresh();
        } else if (id == kWidthLess || id == kWidthMore) newW_ = std::clamp(newW_ + (id == kWidthLess ? -16 : 16), 32, 256);
        else if (id == kHeightLess || id == kHeightMore) newH_ = std::clamp(newH_ + (id == kHeightLess ? -16 : 16), 32, 256);
        else if (id == kLandscapeNext) newLandscape_ = (newLandscape_ + 1) % 3;
        else if (id == kTerrainLess || id == kTerrainMore) newTerrain_ = (newTerrain_ + (id == kTerrainLess ? 15 : 1)) % 16;
        else if (id == kCreate) {
            setMap(EditMap::newWorld(newW_, newH_, newLandscape_, newTerrain_, m.title, m.author));
            closeWindow(Window::NewWorld);
        } else if (id == kTitleField) editing_ = 0;
        else if (id == kAuthorField) editing_ = 1;
        else if (id == kPictureField) editing_ = 2;
        else if (id == kNameField) editing_ = 3;
        else if (id == kLoad) openWindow(Window::Load);
        else if (id == kSave) openWindow(Window::Save);
        else if (id == kTest) openWindow(Window::Test);
        else if (id == kPicture) openWindow(Window::Picture);
        else if (id == kLeave) openWindow(Window::Leave);
        else if (id == kLeaveYes) leaving_ = true;
        else if (id == kLeaveNo) closeWindow(Window::Leave);
        else if (id == kScaleLess) pictureScale_ = std::max(1, pictureScale_ - 1);
        else if (id == kScaleMore) pictureScale_ = std::min(8, pictureScale_ + 1);
        else if (id == kPictureSave) {
            if (savePicture()) closeWindow(Window::Picture);
        } else if (id == kListUp) listFirst_ = std::max(0, listFirst_ - 1);
        else if (id == kListDown) {
            const int count = win == Window::Test ? static_cast<int>(testLines_.size()) + 1 : static_cast<int>(worldFiles_.size());
            if (listFirst_ + (win == Window::Test ? 12 : kListRows) < count) ++listFirst_;
        } else if (id == kFileOk) {
            if (win == Window::Save) {
                if (save(name_)) closeWindow(Window::Save);
            } else {
                fs::path file;
                if (listChosen_ >= 0) file = worldFiles_[static_cast<std::size_t>(listChosen_)];
                for (const fs::path& f : worldFiles_)
                    if (file.empty() && f.stem().string() == name_) file = f;
                if (!file.empty() && load(file)) closeWindow(Window::Load);
            }
        } else if (id == kFileCancel) closeWindow(win);
        else if (id == kMap && minimap_) {
            if (auto n = minimap_->nodeAt(ux * ui_->scale(), uy * ui_->scale())) view_->centerScreenOn(n->x, n->y, screenW_, screenH_);
        }
        return true;
    }
    return true;
}

bool EditorScreen::click(float ux, float uy, int button) {
    const float sw = static_cast<float>(screenW_) / ui_->scale(), sh = static_cast<float>(screenH_) / ui_->scale();
    // The windows, the top one first; a click brings it to the top.
    for (auto it = open_.rbegin(); it != open_.rend(); ++it) {
        const Window win = *it;
        const Layout l = layout(win, sw, sh);
        if (!inside(l.frame, ux, uy)) continue;
        if (button != SDL_BUTTON_LEFT) return true;
        if (inside(Ui::closeButton(l.frame), ux, uy)) {
            closeWindow(win);
            return true;
        }
        open_.erase(std::next(it).base());
        open_.push_back(win);
        if (editing_ >= 0) editing_ = -1;
        return clickWindow(win, l, ux, uy);
    }
    // The toolbar.
    for (int i = 0; i < 11; ++i) {
        if (!inside(toolRect(sw, sh, i), ux, uy)) continue;
        if (button != SDL_BUTTON_LEFT) return true;
        if (i < 7) setMode(kTools[i].mode);
        else if (i - 7 == kQuality) {
            showQuality_ = !showQuality_;
            view_->setQualityOverlay(showQuality_ ? 7 : -1);
        } else {
            const Window w = i - 7 == kOverview ? Window::Overview : i - 7 == kNewWorld ? Window::NewWorld : Window::Options;
            if (isOpen(w)) closeWindow(w);
            else openWindow(w);
        }
        return true;
    }
    // The bar itself.
    return inside({sw / 2 - kBarW / 2, sh - kBarH, kBarW, kBarH}, ux, uy);
}

EditorScreen::Result EditorScreen::event(const SDL_Event& ev, float density) {
    const float s = ui_->scale();
    switch (ev.type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN: {
            const float ux = ev.button.x * density / s, uy = ev.button.y * density / s;
            // A window's title bar: the window moves (and comes to the top).
            if (ev.button.button == SDL_BUTTON_LEFT && ui_->grab(ux, uy)) {
                const float sw = static_cast<float>(screenW_) / s, sh = static_cast<float>(screenH_) / s;
                for (auto it = open_.rbegin(); it != open_.rend(); ++it)
                    if (inside(layout(*it, sw, sh).frame, ux, uy)) {
                        const Window w = *it;
                        open_.erase(std::next(it).base());
                        open_.push_back(w);
                        break;
                    }
                break;
            }
            if (click(ux, uy, ev.button.button)) break;
            if (ev.button.button == SDL_BUTTON_LEFT) painting_ = true;
            else scrolling_ = true;  // the other buttons move the map
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_UP:
            painting_ = scrolling_ = false;
            ui_->release();
            break;
        case SDL_EVENT_MOUSE_MOTION:
            if (ui_->dragging()) ui_->dragTo(ev.motion.x * density / s, ev.motion.y * density / s);
            else if (scrolling_) view_->scrollBy(-ev.motion.xrel * density, -ev.motion.yrel * density);
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (ev.wheel.y == 0) break;
            if (isOpen(Window::Load) || isOpen(Window::Save)) {
                listFirst_ = std::clamp(listFirst_ + (ev.wheel.y > 0 ? -1 : 1), 0, std::max(0, static_cast<int>(worldFiles_.size()) - kListRows));
                break;
            }
            view_->zoomAt(ev.wheel.y > 0 ? 1.25f : 0.8f, ev.wheel.mouse_x * density, ev.wheel.mouse_y * density);
            break;
        case SDL_EVENT_TEXT_INPUT:
            if (editing_ >= 0) {
                // Typed text in the game's own letters (e.g. the Polish edition's
                // ą, ł, ż ...), those its font has; file names in plain letters.
                std::string& t = field(editing_);
                const bool fileName = editing_ >= 2;
                for (char c : utf8ToGameText(ev.text.text)) {
                    const auto ch = static_cast<unsigned char>(c);
                    if (ch < 32 || ch == 127 || t.size() >= (fileName ? 12u : 17u)) continue;
                    if (fileName ? !std::isalnum(ch) && ch != '_' && ch != '-' : !ui_->hasGlyph(ch)) continue;
                    t += c;
                }
            }
            break;
        case SDL_EVENT_KEY_DOWN: {
            const SDL_Keycode k = ev.key.key;
            const bool alt = (ev.key.mod & SDL_KMOD_ALT) != 0;
            if (editing_ >= 0) {
                std::string& t = field(editing_);
                if (k == SDLK_BACKSPACE && !t.empty()) t.pop_back();
                if (k == SDLK_RETURN || k == SDLK_ESCAPE || k == SDLK_TAB) editing_ = -1;
                break;
            }
            if (k >= SDLK_1 && k <= SDLK_4) brush_.size = static_cast<int>(k - SDLK_1);
            else if (k == SDLK_KP_MINUS) brush_.size = std::max(0, brush_.size - 1);
            else if (k == SDLK_KP_PLUS) brush_.size = std::min(3, brush_.size + 1);
            else if (k == SDLK_F2) openWindow(Window::Save);
            else if (k == SDLK_F3) openWindow(Window::Load);
            else if (k == SDLK_F4) openWindow(Window::NewWorld);
            else if (k == SDLK_F5) setMode(EditMap::Mode::Height);
            else if (k == SDLK_F6) setMode(EditMap::Mode::Terrain);
            else if (k == SDLK_F7) setMode(EditMap::Mode::Trees);
            else if (k == SDLK_F8) setMode(EditMap::Mode::Resources);
            else if (k == SDLK_F9) setMode(EditMap::Mode::Objects);
            else if (k == SDLK_F10) setMode(EditMap::Mode::Animals);
            else if (k == SDLK_F11) setMode(EditMap::Mode::Headquarters);
            else if (k == SDLK_F12) openWindow(Window::Test);
            else if (k == SDLK_L) {
                if (isOpen(Window::Overview)) closeWindow(Window::Overview);
                else openWindow(Window::Overview);
            } else if (k == SDLK_SPACE) {
                showQuality_ = !showQuality_;
                view_->setQualityOverlay(showQuality_ ? 7 : -1);
            } else if (k == SDLK_Q && alt) openWindow(Window::Leave);
            else if (k == SDLK_ESCAPE) {
                if (!open_.empty()) closeWindow(open_.back());  // the top window
            } else if (k == SDLK_LEFT) view_->scrollBy(-96 * density, 0);
            else if (k == SDLK_RIGHT) view_->scrollBy(96 * density, 0);
            else if (k == SDLK_UP) view_->scrollBy(0, -96 * density);
            else if (k == SDLK_DOWN) view_->scrollBy(0, 96 * density);
            break;
        }
        default: break;
    }
    if (leaving_) {
        leaving_ = false;
        return Result::Leave;
    }
    return Result::None;
}

void EditorScreen::update() {
    static Uint64 last = 0;
    if (!painting_ || !map_) return;
    const Uint64 now = SDL_GetTicks();
    if (now - last < kToolPeriodMs) return;
    last = now;
    const auto node = nodeUnderPointer();
    if (!node) return;
    const SDL_Keymod mod = SDL_GetModState();
    EditMap::Brush b = brush_;
    b.reverse = (mod & SDL_KMOD_SHIFT) != 0;
    b.erase = (mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
    b.force = (mod & SDL_KMOD_ALT) != 0;
    map_->apply(*node, b);
    refresh();
}

void EditorScreen::draw(int screenW, int screenH) {
    screenW_ = screenW, screenH_ = screenH;
    if (!view_) return;
    ui_->setScale(gameUi_.scale());
    ui_->beginFrame();
    view_->draw(screenW, screenH, SDL_GetTicks());
    const float s = ui_->scale(), sw = static_cast<float>(screenW) / s, sh = static_cast<float>(screenH) / s;
    const SDL_Keymod mod = SDL_GetModState();
    const bool shift = (mod & SDL_KMOD_SHIFT) != 0;

    // On the map, in its zoom: the mountains' resources (a picture per unit,
    // stacked 4 pixels apart: gold, iron, coal, granite), the animals and the
    // start positions' flags (EDITBOB), and the cursor on the brush's nodes.
    if (bobsPalette_) {
        const float z = view_->zoom();
        ui_->setScale(z);
        const MapFile& m = map_->file();
        {
            const SDL_FRect v = view_->viewInNodes(screenW, screenH);
            char name[16];
            std::array<std::optional<std::size_t>, 4> resIcon;
            for (int k = 0; k < 4; ++k) {
                std::snprintf(name, sizeof name, "iocon_%03d", 340 + k);  // gold, iron, coal, granite
                resIcon[static_cast<std::size_t>(k)] = assets_.io.find(name);
            }
            for (int y = static_cast<int>(v.y) - 2; y < static_cast<int>(v.y + v.h) + 6; ++y)
                for (int x = static_cast<int>(v.x) - 2; x < static_cast<int>(v.x + v.w) + 3; ++x) {
                    const NodePos n = map_->wrap(x, y);
                    const u8 r = map_->at(MapFile::Resources, n), a = map_->at(MapFile::Animals, n);
                    if ((r & 0xE0) != 0x40 && a == 0) continue;
                    const SDL_FPoint p = view_->screenOf(n);
                    if ((r & 0xE0) == 0x40 && (r & 7)) {
                        const int kind = (r & 0x18) == 0x10 ? 0 : (r & 0x18) == 0x08 ? 1 : (r & 0x18) == 0 ? 2 : 3;
                        if (auto idx = resIcon[static_cast<std::size_t>(kind)])
                            for (int k = 0; k < (r & 7); ++k)
                                ui_->sprite(assets_.io, static_cast<int>(*idx), p.x / z, p.y / z - 4.0f * static_cast<float>(k), 128, nullptr);
                    }
                    if (a) ui_->sprite(bobs_, a + 18, p.x / z, p.y / z, 128, &*bobsPalette_);
                }
        }
        for (int i = 0; i < MapFile::kMaxPlayers; ++i) {
            const auto k = static_cast<std::size_t>(i);
            if (m.hqX[k] == 0xFFFF) continue;
            const SDL_FPoint p = view_->screenOf({m.hqX[k], m.hqY[k]});
            ui_->sprite(bobs_, kBobFlag + i, p.x / z, p.y / z, 128, &*bobsPalette_);
        }
        bool overWindow = false;
        {
            float mx = 0, my = 0;
            SDL_GetMouseState(&mx, &my);
            SDL_Window* win = SDL_GetRenderWindow(renderer_);
            const float d = win ? SDL_GetWindowPixelDensity(win) : 1.0f;
            for (Window w : open_) overWindow |= inside(layout(w, sw, sh).frame, mx * d / s, my * d / s);
        }
        if (auto c = nodeUnderPointer(); c && !overWindow) {
            std::vector<NodePos> nodes{*c};
            const int rings = brush_.mode == EditMap::Mode::Headquarters ? 0 : brush_.size;
            for (int r = 1; r <= rings; ++r) {
                NodePos n = *c;
                for (int k = 0; k < r; ++k) n = map_->neighbour(n, Dir::NorthWest);
                for (int d = 0; d < kDirections; ++d)
                    for (int k = 0; k < r; ++k) n = map_->neighbour(n, static_cast<Dir>(d)), nodes.push_back(n);
            }
            int bob = kBobDefault;
            if (mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) bob = kBobErase;
            else switch (brush_.mode) {
                    case EditMap::Mode::Height: bob = shift ? kBobLower : kBobRaise; break;
                    case EditMap::Mode::Terrain: bob = kBobTerrain; break;
                    case EditMap::Mode::Trees: bob = shift ? kBobErase : kBobTree; break;
                    case EditMap::Mode::Resources: bob = shift ? kBobDefault : kBobResource; break;
                    case EditMap::Mode::Headquarters: bob = kBobPosition; break;
                    case EditMap::Mode::Objects: bob = shift ? kBobErase : kBobObject; break;
                    case EditMap::Mode::Animals: bob = shift ? kBobErase : kBobAnimal; break;
                }
            for (const NodePos& n : nodes) {
                const SDL_FPoint p = view_->screenOf(n);
                ui_->sprite(bobs_, bob, p.x / z, p.y / z, 128, &*bobsPalette_);
            }
        }
        ui_->setScale(s);
    }

    // The node under the pointer, top left (under the windows).
    if (auto c = nodeUnderPointer()) {
        char buf[64];
        const bool polish = text(1).rfind("Wersja", 0) == 0;
        std::snprintf(buf, sizeof buf, "%s: %d:%d", polish ? "POZYCJA" : "POSITION", c->x, c->y);
        ui_->text(16, 14, buf, Ui::FontSize::Small);
    }

    // The editor's frame and its toolbar.
    ui_->screenFrame(sw, sh);
    ui_->resourcePicture("dskbobic", sw / 2 - kBarW / 2, sh - kBarH);
    for (int i = 0; i < 11; ++i) {
        const SDL_FRect r = toolRect(sw, sh, i);
        const bool on = i < 7 ? brush_.mode == kTools[i].mode
                              : (i - 7 == kQuality && showQuality_) || (i - 7 == kOptions && isOpen(Window::Options)) ||
                                    (i - 7 == kOverview && isOpen(Window::Overview)) || (i - 7 == kNewWorld && isOpen(Window::NewWorld));
        char name[16];
        std::snprintf(name, sizeof name, "iocon_%03d", i < 7 ? kTools[i].icon : kRightIcons[i - 7]);
        if (auto idx = assets_.io.find(name)) ui_->ioIcon(static_cast<int>(*idx), r);
        if (on) {
            // A button switched on: its picture lit.
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 110);
            const SDL_FRect lit{r.x * s, r.y * s, r.w * s, r.h * s};
            SDL_RenderFillRect(renderer_, &lit);
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        }
        ui_->tip(r, text(i < 7 ? kTools[i].tip : kRightTips[i - 7]));
    }

    // The open windows, the top one last.
    for (Window win : open_) {
        const Layout l = layout(win, sw, sh);
        ui_->window(l.frame, text(l.title), &moves_[static_cast<std::size_t>(win)], win == open_.back());
        for (const Layout::Item& it : l.items) {
            using Kind = Layout::Kind;
            if (it.kind == Kind::Colour) {
                // A player's colour (black for the players beyond the maximum).
                if (it.icon >= 0) ui_->fill(it.r, it.icon);
                else {
                    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
                    const SDL_FRect box{it.r.x * s, it.r.y * s, it.r.w * s, it.r.h * s};
                    SDL_RenderFillRect(renderer_, &box);
                }
                continue;
            }
            if (it.kind == Kind::List) {
                // The files, in the small font on black.
                SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
                const SDL_FRect box{it.r.x * s, it.r.y * s, it.r.w * s, it.r.h * s};
                SDL_RenderFillRect(renderer_, &box);
                const float rowH = it.r.h / kListRows;
                for (int i = 0; i < kListRows; ++i) {
                    const int k = it.icon + i;
                    if (k >= static_cast<int>(worldFiles_.size())) break;
                    ui_->text(it.r.x + 3, it.r.y + 2 + rowH * static_cast<float>(i), worldFiles_[static_cast<std::size_t>(k)].stem().string(),
                              Ui::FontSize::Small, k == listChosen_ ? 0x4C : Ui::kTextYellow);
                }
                continue;
            }
            if (it.kind == Kind::Icon) {
                char name[16];
                if (it.icon < 0) {
                    // A button with a picture (the start positions' "go to").
                    ui_->button(it.r, kBackGreen, false, it.disabled);
                    std::snprintf(name, sizeof name, "iocon_%03d", -it.icon);
                    if (auto idx = assets_.io.find(name)) ui_->ioIcon(static_cast<int>(*idx), it.r, it.disabled);
                    continue;
                }
                std::snprintf(name, sizeof name, "iocon_%03d", it.icon);
                if (auto idx = assets_.io.find(name)) ui_->ioIcon(static_cast<int>(*idx), it.r);
                if (it.pressed) {
                    // The chosen one framed (2 pixels around).
                    SDL_SetRenderDrawColor(renderer_, 252, 232, 0, 255);
                    const SDL_FRect box{(it.r.x - 2) * s, (it.r.y - 2) * s, 36 * s, 36 * s};
                    SDL_RenderRect(renderer_, &box);
                }
                continue;
            }
            if (it.id == kMap) {
                if (!minimap_) minimap_ = std::make_unique<Minimap>(renderer_, map_->file(), landscape_);
                minimap_->draw({it.r.x * s, it.r.y * s, it.r.w * s, it.r.h * s}, view_->viewInNodes(screenW, screenH));
                continue;
            }
            const Ui::FontSize f = it.kind == Kind::Small ? Ui::FontSize::Small : Ui::FontSize::Normal;
            if (it.kind == Kind::Button) ui_->button(it.r, it.back, it.pressed, it.disabled);
            if (it.kind == Kind::Field) ui_->button(it.r, kBackGrey, it.pressed);
            if (it.id == kListUp || it.id == kListDown)
                if (auto idx = assets_.io.find(it.id == kListUp ? "iocon_015" : "iocon_016")) ui_->ioIcon(static_cast<int>(*idx), it.r);
            if (it.id == kLeaveYes || it.id == kLeaveNo)
                if (auto idx = assets_.io.find(it.id == kLeaveYes ? "iocon_014" : "iocon_022")) ui_->ioIcon(static_cast<int>(*idx), it.r);
            if (it.kind == Kind::Label && it.pressed) {
                // A chosen player: framed.
                SDL_SetRenderDrawColor(renderer_, 252, 232, 0, 255);
                const SDL_FRect box{it.r.x * s, it.r.y * s, it.r.w * s, it.r.h * s};
                SDL_RenderRect(renderer_, &box);
            }
            const float th = f == Ui::FontSize::Small ? 9 : 11;
            const float tx = it.kind == Kind::Field || win == Window::Test ? it.r.x + 3 : it.r.x + (it.r.w - ui_->textWidth(it.text, f)) / 2;
            if (win == Window::Test && it.kind == Kind::Label) {
                ui_->text(it.r.x, it.r.y, it.text, f);
                continue;
            }
            ui_->text(tx, it.r.y + (it.r.h - th) / 2, it.text, f, it.disabled ? 0x4C : Ui::kTextYellow);
        }
    }

    if (!notice_.empty() && SDL_GetTicks() < noticeUntil_) ui_->text((sw - ui_->textWidth(notice_)) / 2, 40, notice_);
    ui_->drawTip();
}

}  // namespace s2
