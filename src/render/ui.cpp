// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/ui.h"

#include <algorithm>
#include <cmath>

#include "assets/rgba.h"
#include "core/vfs.h"
#include "render/sprite_cache.h"
#include "sim/figures.h"
#include "sim/wares.h"

namespace s2 {

UiAssets loadUiAssets(const Vfs& vfs) {
    UiAssets a;
    a.resource = parseIdxDat(vfs.read("DATA/RESOURCE.IDX"), vfs.read("DATA/RESOURCE.DAT"));
    a.io = parseIdxDat(vfs.read("DATA/IO/IO.IDX"), vfs.read("DATA/IO/IO.DAT"));
    static constexpr const char* kNation[4] = {"ROM", "VIK", "JAP", "AFR"};  // the nation order of the maps
    for (std::size_t i = 0; i < 4; ++i)
        if (auto d = vfs.tryRead(std::string("DATA/MBOB/") + kNation[i] + "_ICON.LST")) a.icons[i] = parseLst(*d);
    for (std::size_t i = 0; i < a.resource.size(); ++i)
        if (const Palette* p = a.resource.palette(i)) {
            a.palette = *p;
            break;
        }
    return a;
}

Ui::Ui(SDL_Renderer* renderer, const UiAssets& assets) : renderer_(renderer), assets_(assets) {
    // The game greys a disabled button with its shadow tables; the port
    // keeps each colour's brightness and drops its hue.
    for (std::size_t i = 0; i < grey_.colors.size(); ++i) {
        const Rgb c = assets_.palette.colors[i];
        const auto y = static_cast<u8>((c.r * 30 + c.g * 59 + c.b * 11) / 100);
        grey_.colors[i] = {y, y, y};
    }
}

Ui::~Ui() {
    for (auto& [k, t] : cache_)
        if (t.texture) SDL_DestroyTexture(t.texture);
    for (auto& [k, t] : bobCache_)
        if (t.texture) SDL_DestroyTexture(t.texture);
}

const Ui::Tex* Ui::tex(const ItemArchive& a, std::size_t index, int color, const Palette* pal) {
    const TexKey key{&a, index, color, pal == &grey_};
    auto it = cache_.find(key);
    if (it == cache_.end()) {
        Tex t;
        if (const Bitmap* b = a.bitmap(index)) {
            t.texture = createRgbaTexture(renderer_, b->width, b->height, bitmapToRgba(*b, pal ? *pal : assets_.palette, color));
            t.w = b->width, t.h = b->height, t.nx = b->nx, t.ny = b->ny;
        }
        it = cache_.emplace(key, t).first;
    }
    return it->second.texture ? &it->second : nullptr;
}

const Ui::Tex* Ui::resource(std::string_view name) {
    auto i = assets_.resource.find(name);
    return i ? tex(assets_.resource, *i) : nullptr;
}

void Ui::blit(const Tex* t, float x, float y) {
    if (!t) return;
    SDL_FRect dst{x * scale_, y * scale_, static_cast<float>(t->w) * scale_, static_cast<float>(t->h) * scale_};
    SDL_RenderTexture(renderer_, t->texture, nullptr, &dst);
}

void Ui::screenFrame(float w, float h) {
    const Tex* m = resource(w >= 1024 ? "msk10_1" : w >= 800 ? "msk_8_1" : "msk_6_1");
    if (m && m->w > 64 && m->h > 64) {
        const float mw = static_cast<float>(m->w), mh = static_cast<float>(m->h);
        constexpr float c = 32;  // corners taken as they are; edges repeated between them
        auto part = [&](SDL_FRect src, SDL_FRect dst) {
            // Repeats src over dst (cut at its far end).
            for (float y = dst.y; y < dst.y + dst.h; y += src.h)
                for (float x = dst.x; x < dst.x + dst.w; x += src.w) {
                    const float pw = std::min(src.w, dst.x + dst.w - x), ph = std::min(src.h, dst.y + dst.h - y);
                    const SDL_FRect s{src.x, src.y, pw, ph}, d{x * scale_, y * scale_, pw * scale_, ph * scale_};
                    SDL_RenderTexture(renderer_, m->texture, &s, &d);
                }
        };
        constexpr float b = 12;  // the frame's width
        part({0, 0, c, c}, {0, 0, c, c});
        part({mw - c, 0, c, c}, {w - c, 0, c, c});
        part({0, mh - c, c, c}, {0, h - c, c, c});
        part({mw - c, mh - c, c, c}, {w - c, h - c, c, c});
        part({c, 0, mw - 2 * c, b}, {c, 0, w - 2 * c, b});
        part({c, mh - b, mw - 2 * c, b}, {c, h - b, w - 2 * c, b});
        part({0, c, b, mh - 2 * c}, {0, c, b, h - 2 * c});
        part({mw - b, c, b, mh - 2 * c}, {w - b, c, b, h - 2 * c});
    }
    // The statues: top left and right, bottom left and right.
    if (const Tex* t = resource("dskbobol")) blit(t, 0, 0);
    if (const Tex* t = resource("dskbobor")) blit(t, w - static_cast<float>(t->w), 0);
    if (const Tex* t = resource("dskbobul")) blit(t, 0, h - static_cast<float>(t->h));
    if (const Tex* t = resource("dskbobur")) blit(t, w - static_cast<float>(t->w), h - static_cast<float>(t->h));
}

void Ui::stripes(SDL_FRect o) {
    tile(tex(assets_.io, 5), {o.x + kSideWidth, o.y + kTitleHeight, o.w - 2 * kSideWidth, o.h - kTitleHeight - kBottomHeight});
}

// Repeats `t` over `r`, cutting the last row and column.
void Ui::tile(const Tex* t, SDL_FRect r) {
    if (!t || t->w <= 0 || t->h <= 0) return;
    for (float y = r.y; y < r.y + r.h; y += static_cast<float>(t->h))
        for (float x = r.x; x < r.x + r.w; x += static_cast<float>(t->w)) {
            float w = std::min(static_cast<float>(t->w), r.x + r.w - x), h = std::min(static_cast<float>(t->h), r.y + r.h - y);
            SDL_FRect src{0, 0, w, h};
            SDL_FRect dst{x * scale_, y * scale_, w * scale_, h * scale_};
            SDL_RenderTexture(renderer_, t->texture, &src, &dst);
        }
}

SDL_FRect Ui::window(SDL_FRect o, std::string_view title, Movable* movable, bool active) {
    if (movable) handles_.push_back({{o.x + 28, o.y, o.w - 56, kTitleHeight}, movable});
    SDL_FRect client{o.x + kSideWidth, o.y + kTitleHeight, o.w - 2 * kSideWidth, o.h - kTitleHeight - kBottomHeight};
    tile(resource("patter01"), client);
    // Sides and bottom.
    tile(resource("leftfram"), {o.x, o.y + kTitleHeight, kSideWidth, o.h - kTitleHeight});
    tile(resource("rghtfram"), {o.x + o.w - kSideWidth, o.y + kTitleHeight, kSideWidth, o.h - kTitleHeight});
    tile(resource("bottfram"), {o.x + kSideWidth, o.y + o.h - kBottomHeight, o.w - 2 * kSideWidth, kBottomHeight});
    // Title bar: left end (with the close button), middle, right end.
    const Tex* left = resource("leftbord");
    const Tex* right = resource("rghtbord");
    float lw = left ? static_cast<float>(left->w) : 0, rw = right ? static_cast<float>(right->w) : 0;
    const bool dragged = movable && movable == dragged_;
    tile(resource(dragged ? "titleslc" : active ? "titleact" : "titlepas"), {o.x + lw, o.y, o.w - lw - rw, kTitleHeight});
    blit(left, o.x, o.y);
    blit(right, o.x + o.w - rw, o.y);
    SDL_FRect c = closeButton(o);
    // The close button: lit under the pointer, pressed while held.
    const bool over = under(c);
    blit(resource(!over ? "closicup" : (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) ? "closicdn" : "closicsl"), c.x, c.y);
    if (!title.empty()) {
        const float tw = textWidth(title, titleFont_);
        text(o.x + (o.w - tw) / 2, o.y + (titleFont_ == FontSize::Small ? 6 : 4), title, titleFont_);
    }
    return client;
}

SDL_FPoint Ui::pointer() const {
    if (fixedPointer_) return *fixedPointer_;
    float mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    SDL_Window* w = SDL_GetRenderWindow(renderer_);
    const float density = w ? SDL_GetWindowPixelDensity(w) : 1.0f;
    return {mx * density / scale_, my * density / scale_};
}

bool Ui::under(SDL_FRect r) const {
    const SDL_FPoint p = pointer();
    return p.x >= r.x && p.x < r.x + r.w && p.y >= r.y && p.y < r.y + r.h;
}

void Ui::button(SDL_FRect r, int back, bool pressed, bool disabled, bool held) {
    // The backgrounds come in pairs (IO.DAT 0..11): the even one lit, for a
    // button under the pointer, the odd one as usual. A pressed (chosen)
    // button does not light up. On a touch screen there is no pointer to
    // follow (the last touch stays where it was): only a button being held lights up.
    const int lit = back & ~1;
    const bool light = held || (!pressed && !disabled && !touch_ && under(r));
    pressed = pressed || held;
    tile(tex(assets_.io, static_cast<std::size_t>(light ? lit : lit + 1), 128, disabled ? &grey_ : nullptr), r);
    // Bevel: light top and left, dark bottom and right (swapped when pressed).
    auto line = [&](float x0, float y0, float x1, float y1, bool light) {
        SDL_SetRenderDrawColor(renderer_, light ? 230 : 40, light ? 220 : 35, light ? 180 : 30, 255);
        SDL_FRect f{x0 * scale_, y0 * scale_, std::max(1.0f, (x1 - x0) * scale_), std::max(1.0f, (y1 - y0) * scale_)};
        SDL_RenderFillRect(renderer_, &f);
    };
    line(r.x, r.y, r.x + r.w, r.y + 1, !pressed);
    line(r.x, r.y, r.x + 1, r.y + r.h, !pressed);
    line(r.x, r.y + r.h - 1, r.x + r.w, r.y + r.h, pressed);
    line(r.x + r.w - 1, r.y, r.x + r.w, r.y + r.h, pressed);
}

void Ui::helpButton(SDL_FRect w, int help) { helpButtonAt({w.x + w.w - kSideWidth - 28, w.y + w.h - kBottomHeight - 28, 26, 26}, help); }

void Ui::helpButtonAt(SDL_FRect r, int help) {
    button(r, 0);
    ioIcon(225, r);
    helpButtons_.push_back({r, help});
}

std::optional<int> Ui::helpAt(float x, float y) const {
    for (auto it = helpButtons_.rbegin(); it != helpButtons_.rend(); ++it)
        if (x >= it->first.x && x < it->first.x + it->first.w && y >= it->first.y && y < it->first.y + it->first.h) return it->second;
    return std::nullopt;
}

void Ui::texture(SDL_Texture* t, SDL_FRect r) {
    const SDL_FRect dst{r.x * scale_, r.y * scale_, r.w * scale_, r.h * scale_};
    SDL_RenderTexture(renderer_, t, nullptr, &dst);
}

SDL_FPoint Ui::ioSize(int index) {
    const Tex* t = tex(assets_.io, static_cast<std::size_t>(index));
    return t ? SDL_FPoint{static_cast<float>(t->w), static_cast<float>(t->h)} : SDL_FPoint{0, 0};
}

void Ui::ioIcon(int index, SDL_FRect r, bool disabled) {
    const Tex* t = tex(assets_.io, static_cast<std::size_t>(index), 128, disabled ? &grey_ : nullptr);
    if (t) blit(t, r.x + (r.w - static_cast<float>(t->w)) / 2, r.y + (r.h - static_cast<float>(t->h)) / 2);
}

void Ui::ioIconFit(int index, SDL_FRect r) {
    const Tex* t = tex(assets_.io, static_cast<std::size_t>(index), 128, nullptr);
    if (!t || t->w <= 0 || t->h <= 0) return;
    const float k = std::min({1.0f, r.w / static_cast<float>(t->w), r.h / static_cast<float>(t->h)});
    const float w = static_cast<float>(t->w) * k, h = static_cast<float>(t->h) * k;
    SDL_FRect dst{(r.x + (r.w - w) / 2) * scale_, (r.y + (r.h - h) / 2) * scale_, w * scale_, h * scale_};
    SDL_RenderTexture(renderer_, t->texture, nullptr, &dst);
}

void Ui::archiveIcon(const ItemArchive& a, int index, SDL_FRect r) {
    if (index < 0) return;
    const Tex* t = tex(a, static_cast<std::size_t>(index));
    if (t) blit(t, r.x + (r.w - static_cast<float>(t->w)) / 2, r.y + (r.h - static_cast<float>(t->h)) / 2);
}

void Ui::buildingIcon(int nation, int gfx, SDL_FRect r) {
    const Tex* t = tex(assets_.icons[static_cast<std::size_t>(nation & 3)], static_cast<std::size_t>(gfx));
    if (t) blit(t, r.x + (r.w - static_cast<float>(t->w)) / 2, r.y + (r.h - static_cast<float>(t->h)) / 2);
}

SDL_FPoint Ui::resourcePicture(std::string_view name, float x, float y) {
    const Tex* t = resource(name);
    if (!t) return {0, 0};
    blit(t, x, y);
    return {static_cast<float>(t->w), static_cast<float>(t->h)};
}

void Ui::mapIcon(int index, SDL_FRect r) {
    if (!map_ || !mapPalette_) return;
    const Tex* t = tex(*map_, static_cast<std::size_t>(index), 128, mapPalette_);
    if (t) blit(t, r.x + (r.w - static_cast<float>(t->w)) / 2, r.y + (r.h - static_cast<float>(t->h)) / 2);
}

void Ui::wareIcon(int wareType, SDL_FRect r) { mapIcon(2250 + wareGraphic(wareType), r); }

// The pointer at one point per original pixel (the size the map is drawn
// at); on a HiDPI screen the system takes the sharper copy at `factor`
// pixels per point. Cursor sizes are in points, so the base picture must
// not be scaled itself.
SDL_Cursor* Ui::createCursor(int factor) const {
    auto i = assets_.resource.find("handa");
    const Bitmap* b = i ? assets_.resource.bitmap(*i) : nullptr;
    if (!b) return nullptr;
    factor = std::max(1, factor);
    Bytes rgba = bitmapToRgba(*b, assets_.palette);
    auto scaled = [&](int f) -> SDL_Surface* {
        SDL_Surface* s = SDL_CreateSurface(b->width * f, b->height * f, SDL_PIXELFORMAT_ABGR8888);
        if (!s) return nullptr;
        auto* dst = static_cast<u8*>(s->pixels);
        for (int y = 0; y < s->h; ++y)
            for (int x = 0; x < s->w; ++x) {
                const u8* p = &rgba[static_cast<std::size_t>(((y / f) * b->width + x / f) * 4)];
                std::copy(p, p + 4, dst + y * s->pitch + x * 4);
            }
        return s;
    };
    SDL_Surface* s = scaled(1);
    if (!s) return nullptr;
    if (factor > 1)
        if (SDL_Surface* hi = scaled(factor)) {
            SDL_AddSurfaceAlternateImage(s, hi);
            SDL_DestroySurface(hi);
        }
    SDL_Cursor* c = SDL_CreateColorCursor(s, b->nx, b->ny);
    SDL_DestroySurface(s);
    return c;
}

SDL_Surface* Ui::createIcon(const ItemArchive& archive, int index, const Palette& palette, int factor) {
    const Bitmap* b = archive.bitmap(static_cast<std::size_t>(index));
    if (!b || b->width <= 0 || b->height <= 0) return nullptr;
    factor = std::max(1, factor);
    Bytes rgba = bitmapToRgba(*b, palette);
    const int side = std::max(b->width, b->height) * factor;
    SDL_Surface* s = SDL_CreateSurface(side, side, SDL_PIXELFORMAT_ABGR8888);
    if (!s) return nullptr;
    SDL_FillSurfaceRect(s, nullptr, 0);  // transparent around it
    const int ox = (side - b->width * factor) / 2, oy = (side - b->height * factor) / 2;
    auto* dst = static_cast<u8*>(s->pixels);
    for (int y = 0; y < b->height * factor; ++y)
        for (int x = 0; x < b->width * factor; ++x) {
            const u8* p = &rgba[static_cast<std::size_t>(((y / factor) * b->width + x / factor) * 4)];
            std::copy(p, p + 4, dst + (y + oy) * s->pitch + (x + ox) * 4);
        }
    return s;
}

const Font* Ui::font(FontSize size) const {
    const char* name = size == FontSize::Small ? "font09" : size == FontSize::Large ? "font14" : "font11";
    auto i = assets_.resource.find(name);
    return i ? assets_.resource.font(*i) : nullptr;
}

bool Ui::hasGlyph(unsigned char c, FontSize size) const {
    const Font* f = font(size);
    return f && f->glyphs[c];
}

float Ui::textWidth(std::string_view s, FontSize size) const {
    const Font* f = font(size);
    if (!f) return 0;
    float w = 0;
    for (unsigned char c : s) {
        const auto& g = f->glyphs[c];
        w += g ? static_cast<float>(g->width) : static_cast<float>(f->dx);
    }
    return w;
}

void Ui::text(float x, float y, std::string_view s, FontSize size, int color) {
    const Font* f = font(size);
    if (!f) return;
    for (unsigned char c : s) {
        const auto& g = f->glyphs[c];
        if (!g) {
            x += static_cast<float>(f->dx);
            continue;
        }
        const TexKey key{nullptr, static_cast<std::size_t>(size) << 8 | c, color, false};
        auto it = cache_.find(key);
        if (it == cache_.end()) {
            Tex t;
            t.texture = createRgbaTexture(renderer_, g->width, g->height, bitmapToRgba(*g, assets_.palette, color));
            t.w = g->width, t.h = g->height;
            it = cache_.emplace(key, t).first;
        }
        blit(&it->second, x, y);
        x += static_cast<float>(g->width);
    }
}

void Ui::label(SDL_FRect r, std::string_view s, FontSize size, int color) {
    if (size == FontSize::Normal && textWidth(s, size) > r.w) size = FontSize::Small;
    const Font* f = font(size);
    const float h = f ? static_cast<float>(f->dy) : 11;
    text(r.x + std::floor((r.w - textWidth(s, size)) / 2), r.y + std::floor((r.h - h) / 2) + 1, s, size, color);
}

void Ui::line(float x0, float y0, float x1, float y1, int paletteIndex) {
    const Rgb& c = assets_.palette.colors[static_cast<std::size_t>(paletteIndex & 0xFF)];
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, 255);
    // Two pixels wide at larger scales, like the game's lines on a 640x480 screen.
    for (float o = 0; o < std::max(1.0f, scale_); o += 1.0f)
        SDL_RenderLine(renderer_, x0 * scale_, y0 * scale_ + o, x1 * scale_, y1 * scale_ + o);
}

void Ui::fill(SDL_FRect r, int paletteIndex) {
    const Rgb& c = assets_.palette.colors[static_cast<std::size_t>(paletteIndex & 0xFF)];
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, 255);
    SDL_FRect f{r.x * scale_, r.y * scale_, r.w * scale_, r.h * scale_};
    SDL_RenderFillRect(renderer_, &f);
}

void Ui::shade(SDL_FRect r) {
    // The game runs the strip through its shadow tables three times; on
    // screen about half the light is left (measured on the game's windows).
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 128);
    SDL_FRect f{r.x * scale_, r.y * scale_, r.w * scale_, r.h * scale_};
    SDL_RenderFillRect(renderer_, &f);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

void Ui::nationSprite(int nation, int index, float x, float y, int player) {
    const ItemArchive* a = nations_[static_cast<std::size_t>(nation & 3)];
    if (a && mapPalette_) sprite(*a, index, x, y, player < 0 ? 128 : 128 + 4 * (player % 7), mapPalette_);
}

void Ui::ioSprite(int index, float x, float y) {
    if (const Tex* t = tex(assets_.io, static_cast<std::size_t>(index))) blit(t, x - static_cast<float>(t->nx), y - static_cast<float>(t->ny));
}

SDL_FPoint Ui::picture(const ItemArchive& a, int index, float x, float y, const Palette* pal) {
    const Tex* t = tex(a, static_cast<std::size_t>(index), 128, pal);
    if (!t) return {0, 0};
    blit(t, x, y);
    return {static_cast<float>(t->w), static_cast<float>(t->h)};
}

void Ui::sprite(const ItemArchive& a, int index, float x, float y, int color, const Palette* pal) {
    if (const Tex* t = tex(a, static_cast<std::size_t>(index), color, pal)) blit(t, x - static_cast<float>(t->nx), y - static_cast<float>(t->ny));
}

void Ui::figure(int nation, int job, int player, float x, float y) {
    if (!jobs_ || !mapPalette_) return;
    // Body frame + 8 * direction + 48 * variant, overlay by link direction +
    // 6 * variant + 12 * frame + 96 * item (see MapView::drawFigure); the
    // register draws direction 2, frame 0.
    constexpr int kDir = 2;
    const JobFigure jf = jobFigure(nation, job);
    const int color = 128 + 4 * (player % 7);
    auto draw = [&](const Bitmap& bm, std::uint64_t key, float dy) {
        key = key << 8 | static_cast<std::uint64_t>(color);
        auto it = bobCache_.find(key);
        if (it == bobCache_.end()) {
            Tex t;
            t.texture = createRgbaTexture(renderer_, bm.width, bm.height, bitmapToRgba(bm, *mapPalette_, color));
            t.w = bm.width, t.h = bm.height, t.nx = bm.nx, t.ny = bm.ny;
            it = bobCache_.emplace(key, t).first;
        }
        if (it->second.texture) blit(&it->second, x - static_cast<float>(it->second.nx), y + dy - static_cast<float>(it->second.ny));
    };
    const std::size_t body = static_cast<std::size_t>(8 * kDir + 48 * jf.variant);
    if (body < jobs_->bodies.size()) draw(jobs_->bodies[body], body, 0);
    const std::size_t link = static_cast<std::size_t>(kDir + 6 * jf.variant + 96 * jf.item);
    if (link < jobs_->links.size()) {
        const BobSet::Link& l = jobs_->links[link];
        if (l.overlay < jobs_->overlays.size() && jobs_->overlayUsed[l.overlay])
            draw(jobs_->overlays[l.overlay], (1ULL << 20) | l.overlay, static_cast<float>(static_cast<s16>(l.flag)));
    }
}

SDL_FPoint Ui::pictureSize(const ItemArchive& a, int index, const Palette* pal) {
    const Tex* t = tex(a, static_cast<std::size_t>(index), 128, pal);
    return t ? SDL_FPoint{static_cast<float>(t->w), static_cast<float>(t->h)} : SDL_FPoint{0, 0};
}

void Ui::tip(SDL_FRect r, std::string_view gameText) {
    if (gameText.empty()) return;
    const SDL_FPoint p = pointer();
    const float ux = p.x, uy = p.y;
    if (ux >= r.x && ux < r.x + r.w && uy >= r.y && uy < r.y + r.h) {
        tip_ = gameText, tipX_ = ux * scale_, tipY_ = uy * scale_;
        tipRect_ = {r.x * scale_, r.y * scale_, r.w * scale_, r.h * scale_};
    }
}

void Ui::drawTip() {
    if (tip_.empty()) return;
    const float old = scale_;
    if (touch_) scale_ *= 1.5f;
    const float w = textWidth(tip_, FontSize::Small) + 8, h = 16;
    // Just above the pointer's tip: the hand points up and left, so whatever
    // size the system draws it at, it never covers that (kept on the screen;
    // below it only at the top of the screen).
    int ow = 0, oh = 0;
    SDL_GetRenderOutputSize(renderer_, &ow, &oh);
    const float sw = static_cast<float>(ow) / scale_, px = tipX_ / scale_, py = tipY_ / scale_;
    SDL_FRect box{std::clamp(px - w / 2, 0.0f, std::max(0.0f, sw - w)), py - h - 6, w, h};
    if (box.y < 0) box.y = py + 48;
    if (touch_) {
        // Above the whole control, clear of the finger on it (below it at the top of the screen).
        const SDL_FRect r{tipRect_.x / scale_, tipRect_.y / scale_, tipRect_.w / scale_, tipRect_.h / scale_};
        box.x = std::clamp(r.x + (r.w - w) / 2, 0.0f, std::max(0.0f, sw - w));
        box.y = r.y - h - 8;
        if (box.y < 0) box.y = r.y + r.h + 8;
    }
    fill(box, 0);
    text(box.x + 4, box.y + 4, tip_, FontSize::Small);
    tip_.clear();
    scale_ = old;
}

bool Ui::grab(float x, float y) {
    // The window drawn last is on top.
    for (auto it = handles_.rbegin(); it != handles_.rend(); ++it) {
        const SDL_FRect& r = it->first;
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
            dragged_ = it->second;
            grabX_ = x - dragged_->dx, grabY_ = y - dragged_->dy;
            // The handle leaves the close button (and the help button) out of the title bar.
            const SDL_FRect c = closeButton({r.x - 28, r.y, r.w + 56, kTitleHeight});
            grabbedClose_ = {c.x + c.w / 2, c.y + c.h / 2};
            return true;
        }
    }
    return false;
}

void Ui::dragTo(float x, float y) {
    if (dragged_) dragged_->dx = x - grabX_, dragged_->dy = y - grabY_;
}

}  // namespace s2
