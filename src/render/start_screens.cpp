// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/start_screens.h"

#include "core/vfs.h"
#include "formats/iff.h"
#include "render/sprite_cache.h"

#include <algorithm>
#include <cstdio>

namespace s2 {

namespace {

constexpr int kBackGreen = 6, kBackStone = 0, kBackRed = 2;  // the game's menu buttons (IO.DAT pairs)
constexpr float kButtonW = 300, kButtonH = 22;

// Button ids.
enum : int {
    kCampaign = 1, kContinue, kLoad, kFreeGame, kQuit, kBack, kStart, kObjective, kCredits, kIntro,
    kWorld = 30, kWorldStart = 31,
    kChapter = 100, kMapItem = 1000, kPlayerItem = 300, kLeaderItem = 320, kMapGroup = 340, kMapPrev = 350, kMapNext = 351,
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
    for (const char* dir : {"DATA/MAPS3", "DATA/MAPS2", "DATA/MAPS4", "WORLDS"}) {
        const int group = std::string(dir) == "DATA/MAPS3" ? 0 : std::string(dir) == "WORLDS" ? 2 : 1;
        std::vector<std::string> files = vfs_.list(dir);
        std::sort(files.begin(), files.end());
        for (const std::string& f : files) {
            std::string path = std::string(dir) + "/" + f;
            Bytes d;
            try {
                d = vfs_.read(path);
            } catch (...) {
                continue;
            }
            if (d.size() < 2352 || std::string(d.begin(), d.begin() + 10) != "WORLD_V1.0") continue;
            MapEntry m;
            m.path = path;
            m.group = group;
            for (std::size_t i = 10; i < 34 && d[i]; ++i) m.title += static_cast<char>(d[i]);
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

// A map's players, each with a leader of the map's nation for it.
void StartScreens::pickMap(int i) {
    selectedMap_ = i;
    const MapEntry& m = maps_[static_cast<std::size_t>(i)];
    inGame_ = m.hasPlayer;
    for (std::size_t p = 0; p < 7; ++p) leaders_[p] = 3 * m.nation[p] + static_cast<int>(p % 3);
}

// The world campaign's continents (the game's table): the three it borders
// (opened by conquering it), the map and where it is on the world map.
struct Continent {
    std::array<int, 3> neighbours;
    const char* map;
    int x, y;  // a point inside it on WORLD.LBM
};
constexpr std::array<Continent, StartScreens::kContinents> kContinentTable = {{
    {{1, 4, 6}, "EUROPE.WLD", 242, 96},
    {{0, 7, -1}, "AFRICA.WLD", 243, 187},
    {{4, 3, -1}, "NAMERICA.WLD", 63, 80},
    {{2, -1, -1}, "SAMERICA.WLD", 119, 190},
    {{2, 0, -1}, "GREEN.WLD", 164, 47},
    {{7, 8, -1}, "AUSTRA.WLD", 429, 262},
    {{0, 8, 7}, "NASIA.WLD", 366, 79},
    {{1, 6, 5}, "SASIA.WLD", 361, 142},
    {{6, 5, -1}, "JAPAN.WLD", 467, 149},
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
        auto mix = [&](Rgb t, int w) { col = {static_cast<u8>((col.r * (100 - w) + t.r * w) / 100), static_cast<u8>((col.g * (100 - w) + t.g * w) / 100), static_cast<u8>((col.b * (100 - w) + t.b * w) / 100)}; };
        if (k >= 0 && conquered_[static_cast<std::size_t>(k)]) mix({40, 80, 220}, 35);
        if (k >= 0 && k == continent_) mix({255, 255, 255}, 30);
        // The sea shows what is behind it.
        rgba[4 * i] = col.r, rgba[4 * i + 1] = col.g, rgba[4 * i + 2] = col.b, rgba[4 * i + 3] = sea ? 0 : 255;
    }
    if (worldTex_) SDL_DestroyTexture(worldTex_);
    worldTex_ = createRgbaTexture(renderer_, worldW_, worldH_, rgba);
    if (worldTex_) SDL_SetTextureBlendMode(worldTex_, SDL_BLENDMODE_BLEND);
}

SDL_FRect StartScreens::worldRect(float sw) const { return {(sw - static_cast<float>(worldW_)) / 2, 44, static_cast<float>(worldW_), static_cast<float>(worldH_)}; }

int StartScreens::continentAt(float x, float y, float sw) const {
    const SDL_FRect r = worldRect(sw);
    const int px = static_cast<int>(x - r.x), py = static_cast<int>(y - r.y);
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
    std::snprintf(path, sizeof path, "GFX/PICS/SETUP%03d.LBM", number);
    try {
        IffImage img = parseIff(vfs_.read(path));
        if (img.palette) {
            Bytes rgba(static_cast<std::size_t>(img.width * img.height) * 4);
            for (std::size_t i = 0; i < img.pixels.size(); ++i) {
                const Rgb& c = img.palette->colors[img.pixels[i]];
                rgba[4 * i] = c.r, rgba[4 * i + 1] = c.g, rgba[4 * i + 2] = c.b, rgba[4 * i + 3] = 255;
            }
            tex = createRgbaTexture(renderer_, img.width, img.height, rgba);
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
    const float cx = (sw - kButtonW) / 2;
    switch (screen_) {
        case Screen::None:
        case Screen::Title:
        case Screen::ChapterEnd:
        case Screen::Credits: break;
        case Screen::Main: {
            // The game's main menu, in its order: the two campaigns, resume, load,
            // unlimited play, the introduction, the credits, quit.
            // On the picture, where the game has them: 200×19 from (57, 141), 30 apart.
            const std::array<std::pair<int, int>, 8> items = {
                {{341, kCampaign}, {573, kWorld}, {342, kContinue}, {343, kLoad}, {344, kFreeGame}, {345, kIntro}, {346, kCredits}, {347, kQuit}}};
            float y = 141;
            for (auto [text, id] : items) {
                Button bt{onPicture({57, y, 200, 19}, sw, sh), text, {}, id};
                if (id == kContinue) bt.enabled = canContinue_;
                b.push_back(bt);
                y += 30;
            }
            break;
        }
        case Screen::Campaign: {
            float y = sh / 2 - 150;
            for (int i = 0; i < 10; ++i) {
                Button bt{{cx, y, kButtonW, kButtonH}, 400 + i, {}, kChapter + i};
                bt.enabled = chapters_[static_cast<std::size_t>(i)];
                b.push_back(bt);
                y += kButtonH + 4;
            }
            b.push_back({{cx, y + 12, kButtonW, kButtonH}, 397, {}, kBack});
            break;
        }
        case Screen::World: {
            const float y = 44 + static_cast<float>(worldH_) + 12;
            Button start{{cx, y, kButtonW, kButtonH}, 574, {}, kWorldStart};
            start.enabled = continent_ >= 0;
            b.push_back(start);
            b.push_back({{cx, y + kButtonH + 6, kButtonW, kButtonH}, 354, {}, kBack});
            break;
        }
        case Screen::FreeGame: {
            // Maps in two columns on the left, players on the right.
            const float colW = 170, rowH = 14, x0 = std::max(8.0f, sw / 2 - 2 * colW - 30), y0 = std::max(8.0f, sh / 2 - 170);
            const int perColumn = 20, perPage = 2 * perColumn;
            // The lists (ONGAME.ENG 576 old maps, 577 new maps, 575 own maps).
            static constexpr int kGroupText[3] = {576, 577, 575};
            for (int g = 0; g < 3; ++g) {
                Button tab{{x0 + static_cast<float>(g) * (colW * 2 / 3 + 3), y0 - kButtonH - 6, colW * 2 / 3, kButtonH}, kGroupText[g], {}, kMapGroup + g};
                tab.selected = g == mapGroup_;
                b.push_back(tab);
            }
            const std::vector<int> shown = mapsShown();
            const int pages = std::max(1, (static_cast<int>(shown.size()) + perPage - 1) / perPage);
            const int page = std::clamp(mapPage_, 0, pages - 1);
            for (int k = page * perPage; k < std::min(static_cast<int>(shown.size()), (page + 1) * perPage); ++k) {
                const int i = shown[static_cast<std::size_t>(k)], at = k - page * perPage;
                const float x = x0 + static_cast<float>(at / perColumn) * (colW + 4);
                const float y = y0 + static_cast<float>(at % perColumn) * rowH;
                Button bt{{x, y, colW, rowH - 1}, -1, maps_[static_cast<std::size_t>(i)].title, kMapItem + i};
                bt.selected = i == selectedMap_;
                b.push_back(bt);
            }
            if (pages > 1) {
                Button prev{{x0, y0 + perColumn * rowH + 4, 60, kButtonH}, -1, "<", kMapPrev};
                prev.enabled = page > 0;
                Button next{{x0 + 2 * colW + 4 - 60, y0 + perColumn * rowH + 4, 60, kButtonH}, -1, ">", kMapNext};
                next.enabled = page + 1 < pages;
                b.push_back(prev);
                b.push_back(next);
            }
            const float px = x0 + 2 * (colW + 4) + 16;
            float y = y0;
            if (!maps_.empty()) {
                const MapEntry& m = maps_[static_cast<std::size_t>(selectedMap_)];
                for (int p = 0; p < 7; ++p) {
                    if (!m.hasPlayer[static_cast<std::size_t>(p)]) continue;
                    Button bt{{px, y, 96, kButtonH}, -1, {}, kPlayerItem + p};
                    bt.selected = inGame_[static_cast<std::size_t>(p)];
                    bt.enabled = p != 0;  // player 0 is the human player
                    b.push_back(bt);
                    Button lead{{px + 100, y, 100, kButtonH}, -1, {}, kLeaderItem + p};
                    lead.selected = inGame_[static_cast<std::size_t>(p)];
                    b.push_back(lead);
                    y += kButtonH + 4;
                }
            }
            b.push_back({{px, y + 8, 200, kButtonH}, -1, {}, kObjective});
            b.push_back({{px, y0 + 20 * rowH - 2 * kButtonH - 8, 200, kButtonH}, 353, {}, kStart});
            b.push_back({{px, y0 + 20 * rowH - kButtonH, 200, kButtonH}, 354, {}, kBack});
            break;
        }
    }
    return b;
}

void StartScreens::draw(Ui& ui, const TextArchive* texts, const TextArchive* names, float sw, float sh) {
    if (screen_ == Screen::None) return;
    // The picture: the title, the menu, the campaign's gate, the map choice.
    int pic = 10;
    switch (screen_) {
        case Screen::Title: pic = 998; break;
        case Screen::Campaign: pic = 896; break;
        case Screen::FreeGame: pic = 15; break;
        case Screen::Credits: pic = 990; break;
        case Screen::World: pic = 896; break;
        case Screen::ChapterEnd: pic = chapterDone_ >= 9 ? 895 : 896; break;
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
    if (screen_ == Screen::Title) return;
    if (screen_ == Screen::ChapterEnd) {
        // ONGAME.ENG 422 "completed chapter %d", centred in (40, 420) 560 x 40 of the picture
        // (none after the last chapter).
        if (chapterDone_ >= 9) return;
        std::string t = texts && texts->strings.size() > 422 && texts->strings[422] ? *texts->strings[422] : std::string{};
        if (auto at = t.find("%d"); at != std::string::npos) t.replace(at, 2, std::to_string(chapterDone_ + 1));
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
            const SDL_FRect r = worldRect(sw);
            const float s = ui.scale();
            const SDL_FRect dst{r.x * s, r.y * s, r.w * s, r.h * s};
            SDL_RenderTexture(renderer_, worldTex_, nullptr, &dst);
        }
    }
    const int titles[] = {0, 340, 394, 348, 0, 394};
    const int titleText = titles[static_cast<int>(screen_) - 1];
    std::string title = gameText(texts, titleText);
    if (screen_ == Screen::Main) {
        // Over the buttons, and the copyright line (355) at the foot, as the game has them.
        const SDL_FRect t = onPicture({57, 56, 200, 16}, sw, sh), c = onPicture({21, 462, 300, 14}, sw, sh);
        ui.text(t.x + (t.w - ui.textWidth(title, Ui::FontSize::Large)) / 2, t.y, title, Ui::FontSize::Large);
        ui.text(c.x, c.y, gameText(texts, 355), Ui::FontSize::Large);
    } else {
        ui.text((sw - ui.textWidth(title, Ui::FontSize::Large)) / 2, 16, title, Ui::FontSize::Large);
    }
    for (const Button& bt : layout(sw, sh)) {
        const bool small = bt.r.h < kButtonH;
        const bool isMap = bt.id >= kMapItem || (bt.id >= kMapGroup && bt.id < kMapGroup + 3);
        const bool green = isMap || (bt.id >= kPlayerItem && bt.id < kLeaderItem + 7) ? bt.selected : bt.enabled;
        // Quitting is red, as in the game.
        ui.button(bt.r, bt.id == kQuit ? kBackRed : green ? kBackGreen : kBackStone, bt.selected);
        std::string label = bt.text >= 0 ? gameText(texts, bt.text) : bt.label;
        if (bt.id >= kPlayerItem && bt.id < kPlayerItem + 7) {
            const int p = bt.id - kPlayerItem;
            label = withNumber(gameText(texts, 349), p + 1);
        }
        if (bt.id >= kLeaderItem && bt.id < kLeaderItem + 7) label = gameText(names, 250 + leaders_[static_cast<std::size_t>(bt.id - kLeaderItem)]);
        if (bt.id == kObjective) label = gameText(texts, 384) + ": " + gameText(texts, 385 + objective_);
        const auto fs = screen_ == Screen::Main ? Ui::FontSize::Large : small || bt.id == kObjective ? Ui::FontSize::Small : Ui::FontSize::Normal;
        if (bt.icon >= 0) {
            ui.ioIcon(bt.icon, bt.r);
            continue;
        }
        const float ty = screen_ == Screen::Main ? (bt.r.h - 14) / 2 : small ? 2 : 5;
        ui.text(bt.r.x + (bt.r.w - ui.textWidth(label, fs)) / 2, bt.r.y + ty, label, fs, bt.enabled ? Ui::kTextYellow : 0x4C);
    }
    if (screen_ == Screen::FreeGame && !maps_.empty()) {
        const MapEntry& m = maps_[static_cast<std::size_t>(selectedMap_)];
        std::string info = gameText(texts, 380);
        char buf[96];
        std::snprintf(buf, sizeof buf, "(%d x %d) - %d", m.width, m.height, m.players);
        if (auto p = info.find("%d"); p != std::string::npos) info = buf + std::string(" ") + info.substr(info.rfind("%d") + 2);
        ui.text((sw - ui.textWidth(info)) / 2, sh - 40, m.title + " " + info);
    }
}

std::optional<StartScreens::Action> StartScreens::click(float x, float y, float sw, float sh) {
    if (screen_ == Screen::Title || screen_ == Screen::ChapterEnd) {
        screen_ = Screen::Main;
        return std::nullopt;
    }
    if (screen_ == Screen::Credits) {
        if (++creditPage_ >= static_cast<int>(creditPages_.size())) screen_ = Screen::Main;
        return std::nullopt;
    }
    if (screen_ == Screen::World) {
        // A continent on the map: chosen when it is open.
        if (const int k = continentAt(x, y, sw); k >= 0) {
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
            case kCredits: show(Screen::Credits); return std::nullopt;
            case kIntro: return actionOf(Action::Kind::Intro);
            case kQuit: return actionOf(Action::Kind::Quit);
            case kBack: screen_ = Screen::Main; return std::nullopt;
            case kObjective: objective_ = (objective_ + 1) % 3; return std::nullopt;
            case kWorld:
                screen_ = Screen::World;
                continent_ = -1, worldDirty_ = true;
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
            Action a = actionOf(Action::Kind::Campaign);
            a.mission = bt.id - kChapter;
            return a;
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

}  // namespace s2
