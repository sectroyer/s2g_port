#include "render/start_screens.h"

#include "core/vfs.h"
#include "formats/iff.h"
#include "render/sprite_cache.h"

#include <algorithm>
#include <cstdio>

namespace s2 {

namespace {

constexpr int kBackGreen = 4, kBackStone = 0;
constexpr float kButtonW = 300, kButtonH = 22;

// Button ids.
enum : int {
    kCampaign = 1, kContinue, kLoad, kFreeGame, kQuit, kBack, kStart, kObjective, kCredits, kIntro,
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

std::vector<StartScreens::Button> StartScreens::layout(float sw, float sh) const {
    std::vector<Button> b;
    const float cx = (sw - kButtonW) / 2;
    switch (screen_) {
        case Screen::None:
        case Screen::Title:
        case Screen::Credits: break;
        case Screen::Main: {
            float y = sh / 2 - 70;
            const std::array<std::pair<int, int>, 7> items = {{{341, kCampaign}, {342, kContinue}, {343, kLoad}, {344, kFreeGame}, {345, kIntro}, {346, kCredits}, {347, kQuit}}};
            for (auto [text, id] : items) {
                Button bt{{cx, y, kButtonW, kButtonH}, text, {}, id};
                if (id == kContinue) bt.enabled = canContinue_;
                b.push_back(bt);
                y += kButtonH + 8;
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
    const int titles[] = {0, 340, 394, 348};
    const int titleText = titles[static_cast<int>(screen_) - 1];
    std::string title = gameText(texts, titleText);
    ui.text((sw - ui.textWidth(title, Ui::FontSize::Large)) / 2, 16, title, Ui::FontSize::Large);
    for (const Button& bt : layout(sw, sh)) {
        const bool small = bt.r.h < kButtonH;
        const bool isMap = bt.id >= kMapItem || (bt.id >= kMapGroup && bt.id < kMapGroup + 3);
        const bool green = isMap || (bt.id >= kPlayerItem && bt.id < kLeaderItem + 7) ? bt.selected : bt.enabled;
        ui.button(bt.r, green ? kBackGreen : kBackStone, bt.selected);
        std::string label = bt.text >= 0 ? gameText(texts, bt.text) : bt.label;
        if (bt.id >= kPlayerItem && bt.id < kPlayerItem + 7) {
            const int p = bt.id - kPlayerItem;
            label = withNumber(gameText(texts, 349), p + 1);
        }
        if (bt.id >= kLeaderItem && bt.id < kLeaderItem + 7) label = gameText(names, 250 + leaders_[static_cast<std::size_t>(bt.id - kLeaderItem)]);
        if (bt.id == kObjective) label = gameText(texts, 384) + ": " + gameText(texts, 385 + objective_);
        const auto fs = small || bt.id == kObjective ? Ui::FontSize::Small : Ui::FontSize::Normal;
        ui.text(bt.r.x + (bt.r.w - ui.textWidth(label, fs)) / 2, bt.r.y + (small ? 2 : 5), label, fs, bt.enabled ? Ui::kTextYellow : 0x4C);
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
    if (screen_ == Screen::Title) {
        screen_ = Screen::Main;
        return std::nullopt;
    }
    if (screen_ == Screen::Credits) {
        if (++creditPage_ >= static_cast<int>(creditPages_.size())) screen_ = Screen::Main;
        return std::nullopt;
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
