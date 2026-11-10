// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/editor_screen.h"

#include "formats/archive.h"
#include "sim/build_quality.h"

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

// Button backgrounds (EDITIO back_00..11, in lit / normal pairs).
constexpr int kBackButton = 6, kBackField = 0;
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
constexpr int kResourceIconBase = 330, kAnimalIconBase = 391;
// The tool's rate while the button is held (frames of the original).
constexpr Uint64 kToolPeriodMs = 40;
constexpr int kListRows = 12;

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
    kLeave, kListUp, kListDown, kLeaveYes, kLeaveNo, kPictureField, kScaleLess, kScaleMore, kPictureSave, kFile0 = 500, kMap = 900
};

}  // namespace

struct EditorScreen::Layout {
    enum class Kind { Label, Small, Button, Field, Icon };
    struct Item {
        Kind kind;
        SDL_FRect r;
        std::string text;
        int id = kNoAction;
        bool pressed = false, disabled = false;
        int icon = -1;  // an EDITIO picture (iocon number)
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
    ui_ = std::make_unique<Ui>(renderer, assets_);
    ui_->setTitleFont(Ui::FontSize::Small);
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

EditorScreen::~EditorScreen() = default;

std::string EditorScreen::text(int id) const {
    return id >= 0 && static_cast<std::size_t>(id) < texts_.strings.size() && texts_.strings[static_cast<std::size_t>(id)]
               ? *texts_.strings[static_cast<std::size_t>(id)]
               : std::string();
}

void EditorScreen::start() {
    // As the editor starts: 96 x 96, all water at height 10.
    setMap(EditMap::newWorld(96, 96, 0, 14, text(58), text(43)));
    name_.clear();
}

void EditorScreen::setMap(EditMap map) {
    const bool sameSize = map_ && map_->width() == map.width() && map_->height() == map.height();
    map_ = std::make_unique<EditMap>(std::move(map));
    if (loadedLandscape_ != map_->file().landscape || !sameSize) {
        view_.reset();
        minimap_.reset();
        if (loadedLandscape_ != map_->file().landscape) {
            landscape_ = loadLandscape(vfs_, map_->file().landscape);
            nations_ = loadNationSprites(vfs_, map_->file().landscape);
            loadedLandscape_ = map_->file().landscape;
            // One palette for the whole screen, as on the editor's VGA: the landscape's.
            assets_.palette = landscape_.palette;
            ui_ = std::make_unique<Ui>(renderer_, assets_);
            ui_->setTitleFont(Ui::FontSize::Small);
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
    if (brush_.mode == EditMap::Mode::Terrain || brush_.mode == EditMap::Mode::Trees || brush_.mode == EditMap::Mode::Objects)
        brush_.choice = choices_[static_cast<std::size_t>(brush_.mode)] =
            std::min(choices_[static_cast<std::size_t>(brush_.mode)], choiceCount() - 1);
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

void EditorScreen::showWindow(const std::string& name) {
    if (name == "options") openWindow(Window::WorldMenu);
    else if (name == "new") openWindow(Window::NewWorld);
    else if (name == "load") openWindow(Window::Load);
    else if (name == "test") openWindow(Window::Test);
    else if (name == "overview") openWindow(Window::Overview);
    else if (name == "leave") openWindow(Window::Leave);
    else if (name == "picture") openWindow(Window::Picture);
    else if (name == "save-picture") savePicture();
    else if (name == "terrain") setMode(EditMap::Mode::Terrain);
    else if (name == "positions") setMode(EditMap::Mode::Headquarters);
}

bool EditorScreen::savePicture() {
    if (pictureName_.empty() || !view_) return false;
    // The whole map drawn at 1/scale into a picture of its own.
    const int pw = map_->width() * 56 / pictureScale_, ph = map_->height() * 28 / pictureScale_;
    SDL_Texture* target = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, pw, ph);
    if (!target) return false;
    const SDL_FPoint cam = view_->camera();
    const float zoom = view_->zoom();
    const bool quality = showQuality_;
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
    view_->setQualityOverlay(quality ? 7 : -1);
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

void EditorScreen::setMode(EditMap::Mode m) {
    brush_.mode = m;
    brush_.choice = choices_[static_cast<std::size_t>(m)];
    openWindow(m == EditMap::Mode::Height ? Window::None : m == EditMap::Mode::Headquarters ? Window::Positions : Window::Choices);
}

void EditorScreen::openWindow(Window w) {
    window_ = w;
    windowMove_ = {};
    editing_ = -1;
    if (w == Window::Load) listWorlds();
    if (w == Window::Test) testLines_ = map_->test();
    if (w == Window::NewWorld) newW_ = map_->width(), newH_ = map_->height(), newLandscape_ = map_->file().landscape;
}

int EditorScreen::choiceCount() const {
    const int l = map_ ? map_->file().landscape : 0;
    switch (brush_.mode) {
        case EditMap::Mode::Terrain: return EditMap::terrainChoices(l);
        case EditMap::Mode::Trees: return EditMap::treeChoices(l);
        case EditMap::Mode::Objects: return EditMap::objectChoices(l);
        case EditMap::Mode::Resources: return 4;
        case EditMap::Mode::Animals: return 6;
        default: return 0;
    }
}

std::string EditorScreen::choiceName(int i) const {
    const int l = map_ ? map_->file().landscape : 0;
    switch (brush_.mode) {
        case EditMap::Mode::Terrain: return text(80 + 17 * l + i);
        case EditMap::Mode::Trees: return text(131 + 11 * l + i);
        case EditMap::Mode::Objects: return text(164 + 9 * l + i);
        case EditMap::Mode::Resources: return text(197 + i);
        case EditMap::Mode::Animals: return text(191 + i);
        default: return {};
    }
}

void EditorScreen::listWorlds() {
    worldFiles_.clear();
    listFirst_ = 0;
    std::error_code ec;
    auto add = [&](const fs::path& dir) {
        for (const auto& e : fs::directory_iterator(dir, ec)) {
            std::string ext = e.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ext == ".swd") worldFiles_.push_back(e.path());
        }
    };
    add(worlds_);  // the ones saved here first
    const auto own = static_cast<std::ptrdiff_t>(worldFiles_.size());
    if (auto dir = vfs_.resolve("WORLDS")) add(*dir);
    std::sort(worldFiles_.begin(), worldFiles_.begin() + own);
    std::sort(worldFiles_.begin() + own, worldFiles_.end());
}

std::optional<NodePos> EditorScreen::nodeUnderPointer() const {
    float mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    SDL_Window* w = SDL_GetRenderWindow(renderer_);
    const float d = w ? SDL_GetWindowPixelDensity(w) : 1.0f;
    return view_ ? view_->nodeAtScreen(mx * d, my * d, screenW_, screenH_) : std::nullopt;
}

// ---- The windows ----

EditorScreen::Layout EditorScreen::layout(float sw, float sh) const {
    using Kind = Layout::Kind;
    Layout l;
    if (window_ == Window::None) return l;
    // A window of `w` x `h`, centred; items are given relative to its outer corner.
    std::vector<Layout::Item> items;
    auto add = [&](Kind k, float x, float y, float w, float h, std::string t, int id = kNoAction, bool pressed = false, bool disabled = false) {
        items.push_back({k, {x, y, w, h}, std::move(t), id, pressed, disabled});
    };
    auto icon = [&](float x, float y, int number, int id, bool chosen) {
        items.push_back({Kind::Icon, {x, y, 32, 32}, {}, id, chosen, false, number});
    };
    float w = 100, h = 100;
    std::optional<SDL_FPoint> at;  // the editor's own place for the window (else centred)
    const int land = std::clamp(map_->file().landscape, 0, 2);
    const MapFile& m = map_->file();
    switch (window_) {
        case Window::WorldMenu:
            // The editor's options, laid out as its own.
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
        case Window::Choices: {
            // A grid of 32 x 32 pictures, 34 apart, the chosen one framed, and its name below.
            const int n = choiceCount();
            int perRow = 6;
            for (const ToolButton& t : kTools)
                if (t.mode == brush_.mode) l.title = t.tip;
            float labelX = 5, labelW = -10;
            switch (brush_.mode) {
                case EditMap::Mode::Terrain: at = SDL_FPoint{0, 0}, w = 219, h = 157, perRow = 6; break;
                case EditMap::Mode::Trees: at = SDL_FPoint{225, 0}, w = 151, h = 34.0f * static_cast<float>(kTreeRows[land]) + 55, perRow = 4, labelX = 0, labelW = 0; break;
                case EditMap::Mode::Objects: at = SDL_FPoint{386, 0}, w = 117, h = 157, perRow = 3; break;
                case EditMap::Mode::Resources: at = SDL_FPoint{513, 110}, w = 151, h = 89, perRow = 4; break;
                case EditMap::Mode::Animals: at = SDL_FPoint{513, 0}, w = 117, h = 123, perRow = 3, labelX = 0, labelW = 0; break;
                default: break;
            }
            for (int i = 0; i < n; ++i) {
                int number = -1;
                switch (brush_.mode) {
                    case EditMap::Mode::Terrain: number = kTerrainIconBase[land] + i; break;
                    case EditMap::Mode::Trees: number = kTreeIcons[land][i]; break;
                    case EditMap::Mode::Objects: number = kObjectIcons[land][i]; break;
                    case EditMap::Mode::Resources: number = kResourceIconBase + i; break;
                    case EditMap::Mode::Animals: number = kAnimalIconBase + i; break;
                    default: break;
                }
                icon(8 + 34.0f * static_cast<float>(i % perRow), 23 + 34.0f * static_cast<float>(i / perRow), number, kChoice0 + i, i == brush_.choice);
            }
            add(Kind::Label, labelX, h - 28, w + labelW, 15, choiceName(brush_.choice));
            break;
        }
        case Window::Positions:
            // The editor's: a "go to" button, the player and its flag per row; the maximum below.
            at = SDL_FPoint{0, 142}, w = 160, h = 222, l.title = 51;
            for (int i = 0; i < 7; ++i) {
                const auto k = static_cast<std::size_t>(i);
                const bool active = i < m.players;
                const float y = 44 + 20.0f * static_cast<float>(i);
                add(Kind::Button, 10, y, 20, 20, "", kGoTo0 + i, false, m.hqX[k] == 0xFFFF);
                add(Kind::Button, 35, y, 75, 20, text(48) + " " + std::to_string(i + 1), kPlayer0 + i, active && i == brush_.choice, !active);
                if (active) items.push_back({Kind::Icon, {120, y, 30, 20}, {}, kPlayer0 + i, false, false, -100 - i});  // its flag
            }
            add(Kind::Label, 10, h - 32, 70, 20, text(52));
            add(Kind::Button, 80, h - 32, 20, 20, "-", kPlayersLess);
            add(Kind::Label, 100, h - 32, 30, 20, std::to_string(m.players));
            add(Kind::Button, 130, h - 32, 20, 20, "+", kPlayersMore);
            break;
        case Window::NewWorld: {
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
            add(Kind::Field, 10, 118, 120, 20, text(33 + newLandscape_), kLandscapeNext);
            add(Kind::Small, 20, 148, 100, 10, text(57));
            add(Kind::Button, 10, 163, 30, 20, "-", kTerrainLess);
            icon(54, 158, kTerrainIconBase[std::clamp(newLandscape_, 0, 2)] + newTerrain_, kNoAction, false);
            add(Kind::Button, 100, 163, 30, 20, "+", kTerrainMore);
            add(Kind::Button, 10, 198, 120, 30, text(2), kCreate);
            break;
        }
        case Window::Load:
            w = 160, h = 30 + 16 * (kListRows + 2), l.title = 44;
            add(Kind::Button, 10, 22, 140, 15, "-", kListUp);
            for (int i = 0; i < kListRows; ++i) {
                const int k = listFirst_ + i;
                if (k >= static_cast<int>(worldFiles_.size())) break;
                add(Kind::Button, 10, 38 + 16.0f * static_cast<float>(i), 140, 15, worldFiles_[static_cast<std::size_t>(k)].stem().string(), kFile0 + i);
            }
            add(Kind::Button, 10, 38 + 16.0f * kListRows, 140, 15, "+", kListDown);
            break;
        case Window::Test:
            w = 320, h = 30 + 14.0f * static_cast<float>(testLines_.size()), l.title = 71;
            for (std::size_t i = 0; i < testLines_.size(); ++i) {
                const EditMap::TestLine& t = testLines_[i];
                std::string s = withNumbers(text(t.text), t.a, t.b);
                if (t.text == 78)
                    for (int k = 0; k < 4; ++k) s += " " + text(197 + k) + ":" + std::to_string(t.percent[static_cast<std::size_t>(k)]) + "%";
                add(Kind::Label, 12, 22 + 14.0f * static_cast<float>(i), 296, 14, s);
            }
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
        case Window::Leave: {
            // "Leave?" with the editor's tick and cross.
            w = 140, h = 80, l.title = 72;
            add(Kind::Label, 10, 24, 120, 14, text(26));
            add(Kind::Button, 20, 44, 40, 26, "", kLeaveYes);
            add(Kind::Button, 80, 44, 40, 26, "", kLeaveNo);
            break;
        }
        case Window::Overview:
            w = 220, h = 30 + 200 / std::max(0.5f, minimap_ ? minimap_->aspect() : 1.0f) + 4, l.title = 10;
            add(Kind::Label, 10, 22, 200, h - 30, "", kMap);
            break;
        case Window::None: break;
    }
    l.frame = windowMove_.moved(at ? SDL_FRect{at->x, at->y, w, h} : SDL_FRect{(sw - w) / 2, std::max(8.0f, (sh - kBarH - h) / 2), w, h});
    for (auto& it : items) it.r.x += l.frame.x, it.r.y += l.frame.y;
    l.items = std::move(items);
    return l;
}

bool EditorScreen::click(float ux, float uy, int button) {
    const float sw = static_cast<float>(screenW_) / ui_->scale(), sh = static_cast<float>(screenH_) / ui_->scale();
    // The open window first.
    const Layout l = layout(sw, sh);
    if (window_ != Window::None && inside(l.frame, ux, uy)) {
        if (button != SDL_BUTTON_LEFT) return true;
        if (inside(Ui::closeButton(l.frame), ux, uy)) {
            openWindow(Window::None);
            return true;
        }
        editing_ = -1;
        for (const Layout::Item& it : l.items) {
            if (it.id == kNoAction || it.disabled || !inside(it.r, ux, uy)) continue;
            const int id = it.id;
            const MapFile& m = map_->file();
            if (id >= kChoice0 && id < kPlayer0) brush_.choice = choices_[static_cast<std::size_t>(brush_.mode)] = id - kChoice0;
            else if (id >= kPlayer0 && id < kGoTo0) brush_.choice = choices_[static_cast<std::size_t>(EditMap::Mode::Headquarters)] = id - kPlayer0;
            else if (id >= kGoTo0 && id < kPlayersLess) {
                const auto k = static_cast<std::size_t>(id - kGoTo0);
                view_->centerScreenOn(static_cast<float>(m.hqX[k]), static_cast<float>(m.hqY[k]), screenW_, screenH_);
            } else if (id == kPlayersLess || id == kPlayersMore) {
                map_->setPlayers(m.players + (id == kPlayersLess ? -1 : 1));
                brush_.choice = std::min(brush_.choice, map_->file().players - 1);
                refresh();
            } else if (id == kWidthLess || id == kWidthMore) newW_ = std::clamp(newW_ + (id == kWidthLess ? -16 : 16), 32, 256);
            else if (id == kHeightLess || id == kHeightMore) newH_ = std::clamp(newH_ + (id == kHeightLess ? -16 : 16), 32, 256);
            else if (id == kLandscapeNext) newLandscape_ = (newLandscape_ + 1) % 3;
            else if (id == kTerrainLess || id == kTerrainMore) newTerrain_ = (newTerrain_ + (id == kTerrainLess ? 15 : 1)) % 16;
            else if (id == kCreate) {
                setMap(EditMap::newWorld(newW_, newH_, newLandscape_, newTerrain_, m.title, m.author));
                openWindow(Window::None);
            } else if (id == kTitleField) editing_ = 0;
            else if (id == kAuthorField) editing_ = 1;
            else if (id == kLoad) openWindow(Window::Load);
            else if (id == kSave) {
                // The file is named after the world (letters and digits, at most 12).
                std::string n;
                for (char c : m.title)
                    if (std::isalnum(static_cast<unsigned char>(c)) && n.size() < 12) n += c;
                save(n.empty() ? "world" : n);
            } else if (id == kTest) openWindow(Window::Test);
            else if (id == kLeave) openWindow(Window::Leave);
            else if (id == kPicture) openWindow(Window::Picture);
            else if (id == kPictureField) editing_ = 2;
            else if (id == kScaleLess) pictureScale_ = std::max(1, pictureScale_ - 1);
            else if (id == kScaleMore) pictureScale_ = std::min(8, pictureScale_ + 1);
            else if (id == kPictureSave) {
                if (savePicture()) openWindow(Window::None);
            }
            else if (id == kLeaveYes) leave();
            else if (id == kLeaveNo) openWindow(Window::None);
            else if (id == kListUp) listFirst_ = std::max(0, listFirst_ - kListRows);
            else if (id == kListDown) {
                if (listFirst_ + kListRows < static_cast<int>(worldFiles_.size())) listFirst_ += kListRows;
            } else if (id >= kFile0 && id < kMap) {
                const int i = listFirst_ + id - kFile0;
                if (i < static_cast<int>(worldFiles_.size()) && load(worldFiles_[static_cast<std::size_t>(i)])) openWindow(Window::None);
            } else if (id == kMap && minimap_) {
                SDL_Window* win = SDL_GetRenderWindow(renderer_);
                const float d = win ? SDL_GetWindowPixelDensity(win) : 1.0f;
                (void)d;
                if (auto n = minimap_->nodeAt(ux * ui_->scale(), uy * ui_->scale())) view_->centerScreenOn(n->x, n->y, screenW_, screenH_);
            }
            break;
        }
        return true;
    }
    // The toolbar.
    for (int i = 0; i < 11; ++i) {
        if (!inside(toolRect(sw, sh, i), ux, uy)) continue;
        if (button != SDL_BUTTON_LEFT) return true;
        if (i < 7) setMode(kTools[i].mode);
        else if (i - 7 == kQuality) {
            showQuality_ = !showQuality_;
            view_->setQualityOverlay(showQuality_ ? 7 : -1);
        } else if (i - 7 == kOverview) openWindow(window_ == Window::Overview ? Window::None : Window::Overview);
        else if (i - 7 == kNewWorld) openWindow(window_ == Window::NewWorld ? Window::None : Window::NewWorld);
        else openWindow(window_ == Window::WorldMenu ? Window::None : Window::WorldMenu);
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
            // A window's title bar: the window moves.
            if (ev.button.button == SDL_BUTTON_LEFT && ui_->grab(ux, uy)) break;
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
            if (ev.wheel.y != 0) view_->zoomAt(ev.wheel.y > 0 ? 1.25f : 0.8f, ev.wheel.mouse_x * density, ev.wheel.mouse_y * density);
            break;
        case SDL_EVENT_TEXT_INPUT:
            if (editing_ >= 0) {
                std::string& t = editing_ == 0 ? map_->file().title : editing_ == 1 ? map_->file().author : pictureName_;
                for (const char* c = ev.text.text; *c; ++c)
                    if (static_cast<unsigned char>(*c) >= 32 && static_cast<unsigned char>(*c) < 127 && t.size() < (editing_ == 2 ? 12u : 17u) &&
                        (editing_ != 2 || std::isalnum(static_cast<unsigned char>(*c)) || *c == '_' || *c == '-'))
                        t += *c;
            }
            break;
        case SDL_EVENT_KEY_DOWN: {
            const SDL_Keycode k = ev.key.key;
            const bool alt = (ev.key.mod & SDL_KMOD_ALT) != 0;
            if (editing_ >= 0) {
                std::string& t = editing_ == 0 ? map_->file().title : editing_ == 1 ? map_->file().author : pictureName_;
                if (k == SDLK_BACKSPACE && !t.empty()) t.pop_back();
                if (k == SDLK_RETURN || k == SDLK_ESCAPE || k == SDLK_TAB) editing_ = -1;
                break;
            }
            if (k >= SDLK_1 && k <= SDLK_4) brush_.size = static_cast<int>(k - SDLK_1);
            else if (k == SDLK_KP_MINUS) brush_.size = std::max(0, brush_.size - 1);
            else if (k == SDLK_KP_PLUS) brush_.size = std::min(3, brush_.size + 1);
            else if (k == SDLK_F2) openWindow(Window::WorldMenu);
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
            else if (k == SDLK_L) openWindow(window_ == Window::Overview ? Window::None : Window::Overview);
            else if (k == SDLK_SPACE) {
                showQuality_ = !showQuality_;
                view_->setQualityOverlay(showQuality_ ? 7 : -1);
            } else if (k == SDLK_Q && alt) openWindow(Window::Leave);
            else if (k == SDLK_ESCAPE) openWindow(Window::None); else if (k == SDLK_LEFT) view_->scrollBy(-96 * density, 0);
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
                            for (int k = 0; k < (r & 7); ++k) ui_->sprite(assets_.io, static_cast<int>(*idx), p.x / z, p.y / z - 4.0f * static_cast<float>(k), 128, nullptr);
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
        if (auto c = nodeUnderPointer(); c && window_ == Window::None) {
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

    // The editor's frame and its toolbar.
    ui_->screenFrame(sw, sh);
    ui_->resourcePicture("dskbobic", sw / 2 - kBarW / 2, sh - kBarH);
    for (int i = 0; i < 11; ++i) {
        const SDL_FRect r = toolRect(sw, sh, i);
        const bool on = i < 7 ? brush_.mode == kTools[i].mode
                              : (i - 7 == kQuality && showQuality_) || (i - 7 == kOptions && window_ == Window::WorldMenu) ||
                                    (i - 7 == kOverview && window_ == Window::Overview) || (i - 7 == kNewWorld && window_ == Window::NewWorld);
        if (on) ui_->button(r, kBackButton, true);
        char name[16];
        std::snprintf(name, sizeof name, "iocon_%03d", i < 7 ? kTools[i].icon : kRightIcons[i - 7]);
        if (auto idx = assets_.io.find(name)) ui_->ioIcon(static_cast<int>(*idx), r);
        ui_->tip(r, text(i < 7 ? kTools[i].tip : kRightTips[i - 7]));
    }

    // The open window.
    if (window_ != Window::None) {
        const Layout l = layout(sw, sh);
        ui_->window(l.frame, text(l.title), &windowMove_);
        for (const Layout::Item& it : l.items) {
            using Kind = Layout::Kind;
            const Ui::FontSize f = it.kind == Kind::Small ? Ui::FontSize::Small : Ui::FontSize::Normal;
            if (it.kind == Kind::Icon) {
                if (it.icon <= -100) {
                    // A player's flag (EDITBOB), standing in the row.
                    if (bobsPalette_) ui_->sprite(bobs_, kBobFlag + (-100 - it.icon), it.r.x + 15, it.r.y + 18, 128, &*bobsPalette_);
                    continue;
                }
                char name[16];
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
            if (it.kind == Kind::Button) ui_->button(it.r, kBackButton, it.pressed, it.disabled);
            if (it.kind == Kind::Field) ui_->button(it.r, kBackField, it.pressed);
            if (it.id == kMap) {
                if (!minimap_) minimap_ = std::make_unique<Minimap>(renderer_, map_->file(), landscape_);
                minimap_->draw({it.r.x * s, it.r.y * s, it.r.w * s, it.r.h * s}, view_->viewInNodes(screenW, screenH));
                continue;
            }
            if (it.id == kLeaveYes || it.id == kLeaveNo)
                if (auto idx = assets_.io.find(it.id == kLeaveYes ? "iocon_014" : "iocon_022")) ui_->ioIcon(static_cast<int>(*idx), it.r);
            const float th = f == Ui::FontSize::Small ? 9 : 11;
            const float tx = it.kind == Kind::Field || window_ == Window::Test ? it.r.x + 3 : it.r.x + (it.r.w - ui_->textWidth(it.text, f)) / 2;
            ui_->text(tx, it.r.y + (it.r.h - th) / 2, it.text, f, it.disabled ? 0x4C : Ui::kTextYellow);
        }
    }

    // The node under the pointer (and the brush size), top left.
    if (auto c = nodeUnderPointer()) {
        char buf[64];
        const bool polish = text(1).rfind("Wersja", 0) == 0;
        std::snprintf(buf, sizeof buf, "%s: %d:%d  (%d)", polish ? "POZYCJA" : "POSITION", c->x, c->y, brush_.size + 1);
        ui_->text(16, 14, buf, Ui::FontSize::Small);
    }
    if (!notice_.empty() && SDL_GetTicks() < noticeUntil_) ui_->text((sw - ui_->textWidth(notice_)) / 2, 40, notice_);
    ui_->drawTip();
}

}  // namespace s2
