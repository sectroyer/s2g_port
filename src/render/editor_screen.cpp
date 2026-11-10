// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/editor_screen.h"

#include "formats/archive.h"
#include "sim/building_types.h"

#include <algorithm>
#include <cstdio>
#include <fstream>

namespace s2 {

namespace {

// The toolbar (37 x 34 buttons along the bottom): the tools from the
// middle − 237, and the building-quality display, a new world and the world
// menu from the middle + 91; the editor's icons (EDITIO).
constexpr float kButtonW = 37, kButtonH = 34;
struct ToolButton {
    EditMap::Mode mode;
    int icon;  // iocon number
    int tip;   // text
};
constexpr ToolButton kTools[7] = {
    {EditMap::Mode::Height, 349, 9},     {EditMap::Mode::Terrain, 348, 8},  {EditMap::Mode::Trees, 346, 37},
    {EditMap::Mode::Resources, 347, 38}, {EditMap::Mode::Objects, 351, 53}, {EditMap::Mode::Animals, 352, 55},
    {EditMap::Mode::Headquarters, 350, 51}};
enum Right { kQuality, kNewWorld, kWorldMenu };
constexpr int kRightIcons[3] = {65, 353, 355};
constexpr int kRightTips[3] = {57, 54, 61};

// Button backgrounds of IO.DAT (stone, and the pressed look).
constexpr int kBack = 4;
// The tool's apply rate while the button is held (frames of the original).
constexpr Uint64 kToolPeriodMs = 40;
constexpr int kRows = 12;  // the load window's list

SDL_FRect toolRect(float sw, float sh, int i) {
    const float x = i < 7 ? sw / 2 - 237 + kButtonW * static_cast<float>(i) : sw / 2 + 91 + kButtonW * static_cast<float>(i - 7);
    return {x, sh - 36, kButtonW, kButtonH};
}

bool inside(SDL_FRect r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

std::string withNumbers(std::string t, int a, int b = 0) {
    char buf[200];
    std::snprintf(buf, sizeof buf, t.c_str(), a, b);
    return buf;
}

}  // namespace

EditorScreen::EditorScreen(SDL_Renderer* renderer, Ui& ui, const Vfs& vfs, fs::path worlds, float mapZoom)
    : renderer_(renderer), ui_(ui), vfs_(vfs), worlds_(std::move(worlds)), mapZoom_(mapZoom) {
    if (auto t = vfs.tryRead("DATA/TXT3/ONGAME.ENG")) texts_ = parseTextArchive(*t);
    if (auto i = vfs.tryRead("DATA/IO/EDITIO.IDX"))
        if (auto d = vfs.tryRead("DATA/IO/EDITIO.DAT")) icons_ = parseIdxDat(*i, *d);
    choices_[static_cast<std::size_t>(EditMap::Mode::Terrain)] = 9;  // a meadow
}

EditorScreen::~EditorScreen() = default;

std::string EditorScreen::text(int id) const {
    return id >= 0 && static_cast<std::size_t>(id) < texts_.strings.size() && texts_.strings[static_cast<std::size_t>(id)]
               ? *texts_.strings[static_cast<std::size_t>(id)]
               : std::string();
}

void EditorScreen::start() {
    setMap(EditMap::newWorld(96, 96, 0, 9, text(58), text(43)));
    name_ = "noname";
}

void EditorScreen::setMap(EditMap map) {
    const bool sameSize = map_ && map_->width() == map.width() && map_->height() == map.height();
    map_ = std::make_unique<EditMap>(std::move(map));
    if (loadedLandscape_ != map_->file().landscape || !view_ || !sameSize) {
        view_.reset();
        if (loadedLandscape_ != map_->file().landscape) {
            landscape_ = loadLandscape(vfs_, map_->file().landscape);
            nations_ = loadNationSprites(vfs_, map_->file().landscape);
            loadedLandscape_ = map_->file().landscape;
        }
    }
    refresh();
    if (!view_) {
        NationSprites ns;
        for (std::size_t i = 0; i < ns.archives.size(); ++i) ns.archives[i] = &nations_[i];
        view_ = std::make_unique<MapView>(renderer_, world_, landscape_, nullptr, ns);
        view_->setBuildings(&hqs_);
        view_->setViewer(-1);
        view_->setZoom(mapZoom_);
        view_->setQualityOverlay(showQuality_ ? 7 : -1);
        int w = 0, h = 0;
        SDL_GetRenderOutputSize(renderer_, &w, &h);
        view_->centerScreenOn(static_cast<float>(map_->width()) / 2, static_cast<float>(map_->height()) / 2, w, h);
    }
    ui_.setMapArchive(&landscape_.objects, &landscape_.palette);
    if (brush_.mode == EditMap::Mode::Terrain || brush_.mode == EditMap::Mode::Trees || brush_.mode == EditMap::Mode::Objects)
        choices_[static_cast<std::size_t>(brush_.mode)] = std::min(choices_[static_cast<std::size_t>(brush_.mode)], choiceCount() - 1);
}

void EditorScreen::refresh() {
    // The view's world: the map's layers, the start positions as headquarters.
    world_ = World(map_->file());
    hqs_.clear();
    for (const World::StartPos& s : world_.startPositions()) {
        Building b;
        b.used = true, b.type = kBuildingHeadquarters, b.player = s.player, b.finished = true;
        b.pos[0] = s.pos.x, b.pos[1] = s.pos.y;
        world_.setObject(s.pos, static_cast<u16>(kObjectBuilding | hqs_.size()));
        hqs_.push_back(b);
    }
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
    notice_ = (out ? text(47) + ": " : std::string("! ")) + file.filename().string();
    noticeUntil_ = SDL_GetTicks() + 3000;
    return static_cast<bool>(out);
}

void EditorScreen::setMode(EditMap::Mode m) {
    brush_.mode = m;
    brush_.choice = choices_[static_cast<std::size_t>(m)];
    openWindow(m == EditMap::Mode::Height ? Window::None : m == EditMap::Mode::Headquarters ? Window::Positions : Window::Choices);
}

void EditorScreen::openWindow(Window w) {
    window_ = w;
    windowMove_ = {};
    editingName_ = false;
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
    const std::size_t own = worldFiles_.size();
    if (auto dir = vfs_.resolve("WORLDS")) add(*dir);
    std::sort(worldFiles_.begin(), worldFiles_.begin() + static_cast<std::ptrdiff_t>(own));
    std::sort(worldFiles_.begin() + static_cast<std::ptrdiff_t>(own), worldFiles_.end());
}

std::optional<NodePos> EditorScreen::nodeUnderPointer() const {
    float mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    SDL_Window* w = SDL_GetRenderWindow(renderer_);
    const float d = w ? SDL_GetWindowPixelDensity(w) : 1.0f;
    return view_ ? view_->nodeAtScreen(mx * d, my * d, screenW_, screenH_) : std::nullopt;
}

// ---- Windows: their frames, drawn and clicked with the same layout ----

namespace {
constexpr float kRowH = 18;
SDL_FRect windowFrame(float sw, float sh, float w, float h, const Movable& m) {
    return m.moved({sw - w - 8, std::max(8.0f, (sh - 40 - h) / 3), w, h});
}
}  // namespace

bool EditorScreen::click(float ux, float uy, int button) {
    const float sw = static_cast<float>(screenW_) / ui_.scale(), sh = static_cast<float>(screenH_) / ui_.scale();
    // The open window first.
    if (window_ != Window::None) {
        float w = 180, h = 0;
        int rows = 0;
        switch (window_) {
            case Window::Choices: rows = choiceCount(); break;
            case Window::Positions: rows = 7 + 1; break;
            case Window::NewWorld: rows = 5; break;
            case Window::WorldMenu: rows = 6; break;
            case Window::Load: rows = kRows + 2, w = 220; break;
            case Window::Test: rows = static_cast<int>(testLines_.size()) + 1, w = 320; break;
            case Window::None: break;
        }
        h = Ui::kTitleHeight + Ui::kBottomHeight + 8 + kRowH * static_cast<float>(rows);
        const SDL_FRect f = windowFrame(sw, sh, w, h, windowMove_);
        if (inside(f, ux, uy)) {
            if (button != SDL_BUTTON_LEFT) return true;
            if (inside(Ui::closeButton(f), ux, uy)) {
                window_ = Window::None;
                return true;
            }
            const float x0 = f.x + Ui::kSideWidth, y0 = f.y + Ui::kTitleHeight + 4, cw = f.w - 2 * Ui::kSideWidth;
            const int row = uy < y0 ? -1 : static_cast<int>((uy - y0) / kRowH);
            const float col = (ux - x0) / cw;  // 0..1 across
            switch (window_) {
                case Window::Choices:
                    if (row >= 0 && row < choiceCount()) brush_.choice = choices_[static_cast<std::size_t>(brush_.mode)] = row;
                    break;
                case Window::Positions:
                    if (row >= 0 && row < 7) {
                        if (col > 0.7f) {
                            // Go to the start position.
                            const auto k = static_cast<std::size_t>(row);
                            if (map_->file().hqX[k] != 0xFFFF)
                                view_->centerScreenOn(static_cast<float>(map_->file().hqX[k]), static_cast<float>(map_->file().hqY[k]), screenW_, screenH_);
                        } else if (row < map_->file().players) {
                            brush_.choice = choices_[static_cast<std::size_t>(EditMap::Mode::Headquarters)] = row;
                        }
                    } else if (row == 7) {
                        map_->setPlayers(map_->file().players + (col < 0.5f ? -1 : 1));
                        brush_.choice = std::min(brush_.choice, map_->file().players - 1);
                        refresh();
                    }
                    break;
                case Window::NewWorld: {
                    const int d = col < 0.5f ? -1 : 1;
                    if (row == 0) newW_ = std::clamp(newW_ + 16 * d, 32, 256);
                    if (row == 1) newH_ = std::clamp(newH_ + 16 * d, 32, 256);
                    if (row == 2) newLandscape_ = (newLandscape_ + 1) % 3;
                    if (row == 3) newTerrain_ = (newTerrain_ + 16 + d) % 16;
                    if (row == 4) {
                        EditMap m = EditMap::newWorld(newW_, newH_, newLandscape_, newTerrain_, map_->file().title, map_->file().author);
                        setMap(std::move(m));
                        window_ = Window::None;
                    }
                    break;
                }
                case Window::WorldMenu:
                    editingName_ = row == 0;
                    if (row == 2) openWindow(Window::Load);
                    if (row == 3) save(name_);
                    if (row == 4) openWindow(Window::Test);
                    break;
                case Window::Load:
                    if (row == 0) listFirst_ = std::max(0, listFirst_ - kRows);
                    else if (row == kRows + 1) {
                        if (listFirst_ + kRows < static_cast<int>(worldFiles_.size())) listFirst_ += kRows;
                    } else if (row > 0) {
                        const int i = listFirst_ + row - 1;
                        if (i < static_cast<int>(worldFiles_.size()) && load(worldFiles_[static_cast<std::size_t>(i)])) window_ = Window::None;
                    }
                    break;
                default: break;
            }
            return true;
        }
    }
    // The toolbar.
    for (int i = 0; i < 10; ++i) {
        if (!inside(toolRect(sw, sh, i), ux, uy)) continue;
        if (button != SDL_BUTTON_LEFT) return true;
        if (i < 7) setMode(kTools[i].mode);
        else if (i - 7 == kQuality) {
            showQuality_ = !showQuality_;
            view_->setQualityOverlay(showQuality_ ? 7 : -1);
        } else if (i - 7 == kNewWorld) openWindow(Window::NewWorld);
        else openWindow(window_ == Window::WorldMenu ? Window::None : Window::WorldMenu);
        return true;
    }
    return false;
}

EditorScreen::Result EditorScreen::event(const SDL_Event& ev, float density) {
    switch (ev.type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN: {
            const float s = ui_.scale();
            if (click(ev.button.x * density / s, ev.button.y * density / s, ev.button.button)) break;
            if (ev.button.button == SDL_BUTTON_LEFT) painting_ = true;
            else scrolling_ = true;  // the other buttons move the map
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_UP: painting_ = scrolling_ = false; break;
        case SDL_EVENT_MOUSE_MOTION:
            if (scrolling_) view_->scrollBy(-ev.motion.xrel * density, -ev.motion.yrel * density);
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (ev.wheel.y != 0) view_->zoomAt(ev.wheel.y > 0 ? 1.25f : 0.8f, ev.wheel.mouse_x * density, ev.wheel.mouse_y * density);
            break;
        case SDL_EVENT_TEXT_INPUT:
            if (editingName_)
                for (const char* c = ev.text.text; *c; ++c)
                    if (std::isalnum(static_cast<unsigned char>(*c)) || *c == '_' || *c == '-')
                        if (name_.size() < 12) name_ += *c;
            break;
        case SDL_EVENT_KEY_DOWN: {
            const SDL_Keycode k = ev.key.key;
            const bool alt = (ev.key.mod & SDL_KMOD_ALT) != 0;
            if (editingName_) {
                if (k == SDLK_BACKSPACE && !name_.empty()) name_.pop_back();
                if (k == SDLK_RETURN || k == SDLK_ESCAPE) editingName_ = false;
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
            else if (k == SDLK_SPACE) {
                showQuality_ = !showQuality_;
                view_->setQualityOverlay(showQuality_ ? 7 : -1);
            } else if (k == SDLK_Q && alt) return Result::Leave;
            else if (k == SDLK_ESCAPE) {
                if (window_ != Window::None) window_ = Window::None;
                else return Result::Leave;
            } else if (k == SDLK_LEFT) view_->scrollBy(-96 * density, 0);
            else if (k == SDLK_RIGHT) view_->scrollBy(96 * density, 0);
            else if (k == SDLK_UP) view_->scrollBy(0, -96 * density);
            else if (k == SDLK_DOWN) view_->scrollBy(0, 96 * density);
            break;
        }
        default: break;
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
    view_->draw(screenW, screenH, SDL_GetTicks());
    const float s = ui_.scale(), sw = static_cast<float>(screenW) / s, sh = static_cast<float>(screenH) / s;

    // The brush under the pointer: its nodes marked.
    if (auto c = nodeUnderPointer(); c && window_ == Window::None) {
        std::vector<NodePos> nodes{*c};
        const int rings = brush_.mode == EditMap::Mode::Headquarters ? 0 : brush_.size;
        for (int r = 1; r <= rings; ++r) {
            NodePos n = *c;
            for (int k = 0; k < r; ++k) n = map_->neighbour(n, Dir::NorthWest);
            for (int d = 0; d < kDirections; ++d)
                for (int k = 0; k < r; ++k) n = map_->neighbour(n, static_cast<Dir>(d)), nodes.push_back(n);
        }
        SDL_SetRenderDrawColor(renderer_, 255, 255, 0, 255);
        for (const NodePos& n : nodes) {
            const SDL_FPoint p = view_->screenOf(n);
            const float r = 2 * s;
            const SDL_FRect box{p.x - r, p.y - r, 2 * r, 2 * r};
            SDL_RenderRect(renderer_, &box);
        }
    }

    // The toolbar.
    for (int i = 0; i < 10; ++i) {
        const SDL_FRect r = toolRect(sw, sh, i);
        const bool on = i < 7 ? brush_.mode == kTools[i].mode : (i - 7 == kQuality && showQuality_) || (i - 7 == kWorldMenu && window_ == Window::WorldMenu);
        ui_.button(r, kBack, on);
        const int icon = i < 7 ? kTools[i].icon : kRightIcons[i - 7];
        char name[16];
        std::snprintf(name, sizeof name, "iocon_%03d", icon);
        if (auto idx = icons_.find(name)) ui_.archiveIcon(icons_, static_cast<int>(*idx), r);
        ui_.tip(r, text(i < 7 ? kTools[i].tip : kRightTips[i - 7]));
    }

    // The open window.
    if (window_ != Window::None) {
        float w = 180;
        int rows = 0, title = 0;
        switch (window_) {
            case Window::Choices:
                rows = choiceCount();
                for (const ToolButton& t : kTools)
                    if (t.mode == brush_.mode) title = t.tip;
                break;
            case Window::Positions: rows = 8, title = 51; break;
            case Window::NewWorld: rows = 5, title = 54; break;
            case Window::WorldMenu: rows = 6, title = 61; break;
            case Window::Load: rows = kRows + 2, w = 220, title = 44; break;
            case Window::Test: rows = static_cast<int>(testLines_.size()) + 1, w = 320, title = 60; break;
            case Window::None: break;
        }
        const float h = Ui::kTitleHeight + Ui::kBottomHeight + 8 + kRowH * static_cast<float>(rows);
        const SDL_FRect f = windowFrame(sw, sh, w, h, windowMove_);
        ui_.window(f, text(title), &windowMove_);
        const float x0 = f.x + Ui::kSideWidth, y0 = f.y + Ui::kTitleHeight + 4, cw = f.w - 2 * Ui::kSideWidth;
        auto rowRect = [&](int i, float from = 0, float to = 1) {
            return SDL_FRect{x0 + cw * from, y0 + kRowH * static_cast<float>(i), cw * (to - from), kRowH - 1};
        };
        auto label = [&](SDL_FRect r, const std::string& t, bool centred = true) {
            const float tx = centred ? r.x + (r.w - ui_.textWidth(t)) / 2 : r.x + 4;
            ui_.text(tx, r.y + (r.h - 11) / 2, t);
        };
        auto choiceRow = [&](int i, const std::string& t, bool chosen) {
            const SDL_FRect r = rowRect(i);
            ui_.button(r, kBack, chosen);
            label(r, t);
        };
        auto stepper = [&](int i, const std::string& t) {
            ui_.button(rowRect(i, 0, 0.18f), kBack), label(rowRect(i, 0, 0.18f), "-");
            ui_.button(rowRect(i, 0.82f, 1), kBack), label(rowRect(i, 0.82f, 1), "+");
            label(rowRect(i, 0.18f, 0.82f), t);
        };
        const MapFile& m = map_->file();
        switch (window_) {
            case Window::Choices:
                for (int i = 0; i < rows; ++i) choiceRow(i, choiceName(i), i == brush_.choice);
                break;
            case Window::Positions:
                for (int i = 0; i < 7; ++i) {
                    const auto k = static_cast<std::size_t>(i);
                    const bool active = i < m.players;
                    ui_.button(rowRect(i, 0, 0.7f), kBack, active && i == brush_.choice, !active);
                    label(rowRect(i, 0, 0.7f), text(48) + " " + std::to_string(i + 1) + (m.hqX[k] != 0xFFFF ? " *" : ""));
                    ui_.button(rowRect(i, 0.7f, 1), kBack, false, m.hqX[k] == 0xFFFF), label(rowRect(i, 0.7f, 1), text(50));
                }
                stepper(7, text(52) + ": " + std::to_string(m.players));
                break;
            case Window::NewWorld:
                stepper(0, text(30) + ": " + std::to_string(newW_));
                stepper(1, text(31) + ": " + std::to_string(newH_));
                choiceRow(2, text(32) + ": " + text(33 + newLandscape_), false);
                stepper(3, text(80 + 17 * newLandscape_ + newTerrain_));
                choiceRow(4, text(36), false);
                break;
            case Window::WorldMenu:
                choiceRow(0, text(56) + ": " + name_ + (editingName_ ? "_" : ""), editingName_);
                label(rowRect(1), text(59) + ": " + m.author);
                choiceRow(2, text(46), false);
                choiceRow(3, text(47), false);
                choiceRow(4, text(60), false);
                label(rowRect(5), m.title);
                break;
            case Window::Load:
                choiceRow(0, "-", false);
                for (int i = 0; i < kRows; ++i) {
                    const int k = listFirst_ + i;
                    if (k >= static_cast<int>(worldFiles_.size())) break;
                    choiceRow(i + 1, worldFiles_[static_cast<std::size_t>(k)].stem().string(), false);
                }
                choiceRow(kRows + 1, "+", false);
                break;
            case Window::Test:
                for (std::size_t i = 0; i < testLines_.size(); ++i) {
                    const EditMap::TestLine& l = testLines_[i];
                    std::string t = withNumbers(text(l.text), l.a, l.b);
                    if (l.text == 78)
                        for (int k = 0; k < 4; ++k) t += " " + text(197 + k) + ":" + std::to_string(l.percent[static_cast<std::size_t>(k)]) + "%";
                    label(rowRect(static_cast<int>(i)), t, false);
                }
                break;
            case Window::None: break;
        }
    }

    // The brush size and the cursor's node, along the top.
    if (auto c = nodeUnderPointer()) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%d:%d  [%d]", c->x, c->y, brush_.size + 1);
        ui_.text(16, 16, buf);
    }
    if (!notice_.empty() && SDL_GetTicks() < noticeUntil_) ui_.text((sw - ui_.textWidth(notice_)) / 2, 40, notice_);
    ui_.drawTip();
}

}  // namespace s2
