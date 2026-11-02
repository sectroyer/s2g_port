// s2g — game entry point. For now: validates the game dir and shows a menu
// background from the original data to prove the asset pipeline end to end.

#include "core/config.h"
#include "core/vfs.h"
#include "formats/iff.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <optional>
#include <string>

namespace fs = std::filesystem;

namespace {

constexpr int kLogicalWidth = 640;
constexpr int kLogicalHeight = 480;
constexpr const char* kSplashImage = "GFX/PICS/SETUP013.LBM";

SDL_Texture* loadIffTexture(SDL_Renderer* ren, const s2::Vfs& vfs, const char* rel) {
    s2::IffImage img = s2::parseIff(vfs.read(rel));
    if (!img.palette) return nullptr;
    std::vector<s2::u8> rgba(img.pixels.size() * 4);
    for (std::size_t i = 0; i < img.pixels.size(); ++i) {
        const s2::Rgb& c = img.palette->colors[img.pixels[i]];
        rgba[i * 4] = c.r, rgba[i * 4 + 1] = c.g, rgba[i * 4 + 2] = c.b, rgba[i * 4 + 3] = 255;
    }
    SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, img.width, img.height);
    if (!tex) return nullptr;
    SDL_UpdateTexture(tex, nullptr, rgba.data(), img.width * 4);
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
    return tex;
}

}  // namespace

int main(int argc, char** argv) {
    std::optional<fs::path> explicitDir;
    bool remember = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--game-dir" && i + 1 < argc) explicitDir = argv[++i];
        else if (a == "--save-game-dir") remember = true;
    }

    auto dir = s2::findGameDir(explicitDir);
    if (!dir) {
        std::fprintf(stderr,
                     "Settlers II installation not configured.\n"
                     "Run with --game-dir <path> [--save-game-dir], set S2_GAME_DIR, or edit %s\n",
                     s2::configFilePath().string().c_str());
        return 2;
    }
    s2::GameDirCheck check = s2::checkGameDir(*dir);
    if (!check.ok) {
        std::fprintf(stderr, "%s does not look like a Settlers II installation. Missing:\n", dir->string().c_str());
        for (const auto& m : check.missing) std::fprintf(stderr, "  %s\n", m.c_str());
        return 2;
    }
    if (remember && !s2::saveGameDir(*dir)) std::fprintf(stderr, "warning: could not save config\n");
    s2::Vfs vfs(*dir);

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    if (!SDL_CreateWindowAndRenderer("The Settlers II", kLogicalWidth * 2, kLogicalHeight * 2,
                                     SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY, &win, &ren)) {
        std::fprintf(stderr, "window creation failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetRenderLogicalPresentation(ren, kLogicalWidth, kLogicalHeight, SDL_LOGICAL_PRESENTATION_LETTERBOX);

    SDL_Texture* splash = nullptr;
    try {
        splash = loadIffTexture(ren, vfs, kSplashImage);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "failed to load %s: %s\n", kSplashImage, e.what());
    }

    bool running = true;
    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) running = false;
            if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.key == SDLK_ESCAPE) running = false;
        }
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        if (splash) SDL_RenderTexture(ren, splash, nullptr, nullptr);
        SDL_RenderPresent(ren);
    }

    if (splash) SDL_DestroyTexture(splash);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
