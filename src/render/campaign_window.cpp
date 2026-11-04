// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/campaign_window.h"

namespace s2 {

SDL_FRect CampaignWindow::frame(float sw, float sh) const {
    float h = Ui::kTitleHeight + Ui::kBottomHeight + 12 + kRow * static_cast<float>(missions_.size());
    return moved({(sw - kW) / 2, std::max(10.0f, (sh - h) / 2), kW, h});
}

void CampaignWindow::draw(Ui& ui, float sw, float sh) {
    if (!open_) return;
    SDL_FRect f = frame(sw, sh);
    ui.window(f, "", this);
    float y = f.y + Ui::kTitleHeight + 6;
    for (const Mission& m : missions_) {
        SDL_FRect r{f.x + Ui::kSideWidth + 6, y, kW - 2 * Ui::kSideWidth - 12, kRow - 3};
        ui.button(r, m.open ? 6 : 0);  // green when open, grey stone when not yet
        ui.text(r.x + 8, r.y + 4, m.title, Ui::FontSize::Normal, m.open ? Ui::kTextYellow : 0x4C);
        y += kRow;
    }
}

std::optional<int> CampaignWindow::click(float x, float y, float sw, float sh, bool* inside) const {
    *inside = false;
    if (!open_) return std::nullopt;
    SDL_FRect f = frame(sw, sh);
    *inside = x >= f.x && x < f.x + f.w && y >= f.y && y < f.y + f.h;
    if (!*inside) return std::nullopt;
    float top = f.y + Ui::kTitleHeight + 6;
    if (y < top) return std::nullopt;
    std::size_t row = static_cast<std::size_t>((y - top) / kRow);
    if (row >= missions_.size() || !missions_[row].open) return std::nullopt;
    return missions_[row].number;
}

CampaignProgress CampaignProgress::load(const std::string& path) {
    CampaignProgress p;
    p.open[0] = true;  // the first mission is always open
    std::size_t size = 0;
    void* data = SDL_LoadFile(path.c_str(), &size);
    if (!data) return p;
    const char* c = static_cast<const char*>(data);
    for (std::size_t i = 0; i < size && i < p.open.size(); ++i) p.open[i] = p.open[i] || c[i] == '1';
    SDL_free(data);
    return p;
}

bool CampaignProgress::save(const std::string& path) const {
    char buf[30];
    for (std::size_t i = 0; i < 30; ++i) buf[i] = open[i] ? '1' : '0';
    SDL_IOStream* f = SDL_IOFromFile(path.c_str(), "wb");
    if (!f) return false;
    bool ok = SDL_WriteIO(f, buf, sizeof buf) == sizeof buf;
    SDL_CloseIO(f);
    return ok;
}

}  // namespace s2
