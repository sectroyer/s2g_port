// s2g — game entry point.
//
// Uses SDL's callback entry points (SDL_AppInit/Event/Iterate/Quit) so the
// platform owns the main loop; this is what the browser and iOS builds need.
//
// Current state: map viewer.
//   s2g [--game-dir DIR] [--save-game-dir] [--map PATH] [--zoom Z]
//       [--center X,Y] [--screenshot OUT.bmp]
// Controls: drag (any mouse button / touch) to scroll, wheel or +/- to zoom,
// arrow keys to scroll, M toggles the minimap (click it to jump), Esc quits.

#define SDL_MAIN_USE_CALLBACKS 1
#include "core/config.h"
#include "core/text_encoding.h"
#include "core/vfs.h"
#include "formats/map.h"
#include "render/map_view.h"
#include "render/minimap.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <memory>
#include <optional>
#include <string>

namespace fs = std::filesystem;

namespace {

constexpr const char* kDefaultMap = "DATA/MAPS2/EUROPE.WLD";
constexpr int kDefaultWindowW = 1280;
constexpr int kDefaultWindowH = 800;
constexpr float kKeyScrollPx = 24.0f;
constexpr float kZoomStep = 1.25f;
constexpr float kMinimapFraction = 0.25f;  // of the window width
constexpr float kMinimapMargin = 8.0f;     // points

struct App {
    std::unique_ptr<s2::Vfs> vfs;
    s2::MapFile map;
    s2::LandscapeAssets landscape;
    std::unique_ptr<s2::MapView> view;
    std::unique_ptr<s2::Minimap> minimap;
    bool showMinimap = true;
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    bool dragging = false;
    std::optional<std::string> screenshotPath;
};

struct Options {
    std::optional<fs::path> gameDir;
    bool saveGameDir = false;
    std::string map = kDefaultMap;
    float zoom = 0;  // 0 = pick from display density
    std::optional<std::pair<int, int>> center;
    std::optional<std::string> screenshot;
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
        auto v = next();
        if (!v) return std::nullopt;
        if (a == "--game-dir") o.gameDir = *v;
        else if (a == "--map") o.map = *v;
        else if (a == "--zoom") o.zoom = std::stof(*v);
        else if (a == "--screenshot") o.screenshot = *v;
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
    return SDL_APP_FAILURE;
}

bool saveScreenshot(SDL_Renderer* ren, const std::string& path) {
    SDL_Surface* s = SDL_RenderReadPixels(ren, nullptr);
    if (!s) return false;
    bool ok = SDL_SaveBMP(s, path.c_str());
    SDL_DestroySurface(s);
    return ok;
}

}  // namespace

SDL_AppResult SDL_AppInit(void** appstate, int argc, char** argv) {
    auto opts = parseArgs(argc, argv);
    if (!opts) {
        std::fprintf(stderr,
                     "usage: s2g [--game-dir DIR] [--save-game-dir] [--map PATH] [--zoom Z] [--center X,Y] "
                     "[--screenshot OUT.bmp]\n");
        return SDL_APP_FAILURE;
    }
    auto dir = s2::findGameDir(opts->gameDir);
    if (!dir)
        return fail("Settlers II installation not configured.\n"
                    "Run with --game-dir <path> [--save-game-dir], set S2_GAME_DIR, or edit %s",
                    s2::configFilePath().string());
    s2::GameDirCheck check = s2::checkGameDir(*dir);
    if (!check.ok) {
        std::string missing;
        for (const auto& m : check.missing) missing += "\n  " + m;
        return fail("Not a Settlers II installation. Missing:%s", missing);
    }
    if (opts->saveGameDir && !s2::saveGameDir(*dir)) std::fprintf(stderr, "warning: could not save config\n");

    auto app = std::make_unique<App>();
    app->vfs = std::make_unique<s2::Vfs>(*dir);
    app->screenshotPath = opts->screenshot;
    try {
        app->map = s2::parseMap(app->vfs->read(opts->map));
        app->landscape = s2::loadLandscape(*app->vfs, app->map.landscape);
    } catch (const std::exception& e) {
        return fail("failed to load map: %s", e.what());
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) return fail("SDL_Init failed: %s", SDL_GetError());
    std::string title = "The Settlers II - " + s2::gameTextToUtf8(app->map.title);
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (app->screenshotPath) flags |= SDL_WINDOW_HIDDEN;
    if (!SDL_CreateWindowAndRenderer(title.c_str(), kDefaultWindowW, kDefaultWindowH, flags, &app->window,
                                     &app->renderer))
        return fail("window creation failed: %s", SDL_GetError());
    SDL_SetRenderVSync(app->renderer, 1);

    app->view = std::make_unique<s2::MapView>(app->renderer, app->map, app->landscape);
    app->minimap = std::make_unique<s2::Minimap>(app->renderer, app->map, app->landscape);
    app->view->setZoom(opts->zoom > 0 ? opts->zoom : SDL_GetWindowPixelDensity(app->window));
    int cx = app->map.width / 2, cy = app->map.height / 2;
    if (opts->center) cx = opts->center->first, cy = opts->center->second;
    else if (app->map.hqX[0] != 0xFFFF) cx = app->map.hqX[0], cy = app->map.hqY[0];
    app->view->centerOnNode(cx, cy);
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(app->renderer, &w, &h);
    app->view->scrollBy(-static_cast<float>(w) / 2, -static_cast<float>(h) / 2);

    *appstate = app.release();
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* ev) {
    auto* app = static_cast<App*>(appstate);
    float density = SDL_GetWindowPixelDensity(app->window);
    switch (ev->type) {
        case SDL_EVENT_QUIT: return SDL_APP_SUCCESS;
        case SDL_EVENT_KEY_DOWN:
            switch (ev->key.key) {
                case SDLK_ESCAPE: return SDL_APP_SUCCESS;
                case SDLK_LEFT: app->view->scrollBy(-kKeyScrollPx * density, 0); break;
                case SDLK_RIGHT: app->view->scrollBy(kKeyScrollPx * density, 0); break;
                case SDLK_UP: app->view->scrollBy(0, -kKeyScrollPx * density); break;
                case SDLK_DOWN: app->view->scrollBy(0, kKeyScrollPx * density); break;
                case SDLK_EQUALS:
                case SDLK_KP_PLUS: app->view->setZoom(app->view->zoom() * kZoomStep); break;
                case SDLK_MINUS:
                case SDLK_KP_MINUS: app->view->setZoom(app->view->zoom() / kZoomStep); break;
                case SDLK_M: app->showMinimap = !app->showMinimap; break;
                default: break;
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN: {
            float sx = ev->button.x * density, sy = ev->button.y * density;
            if (app->showMinimap) {
                if (auto node = app->minimap->nodeAt(sx, sy)) {
                    int w = 0, h = 0;
                    SDL_GetRenderOutputSize(app->renderer, &w, &h);
                    app->view->centerScreenOn(node->x, node->y, w, h);
                    break;
                }
            }
            app->dragging = true;
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_UP: app->dragging = false; break;
        case SDL_EVENT_MOUSE_MOTION:
            if (app->dragging) app->view->scrollBy(-ev->motion.xrel * density, -ev->motion.yrel * density);
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (ev->wheel.y != 0)
                app->view->zoomAt(ev->wheel.y > 0 ? kZoomStep : 1 / kZoomStep, ev->wheel.mouse_x * density,
                                  ev->wheel.mouse_y * density);
            break;
        default: break;
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void* appstate) {
    auto* app = static_cast<App*>(appstate);
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(app->renderer, &w, &h);
    SDL_SetRenderDrawColor(app->renderer, 0, 0, 0, 255);
    SDL_RenderClear(app->renderer);
    app->view->draw(w, h, SDL_GetTicks());
    if (app->showMinimap) {
        float m = kMinimapMargin * SDL_GetWindowPixelDensity(app->window);
        float mw = static_cast<float>(w) * kMinimapFraction;
        app->minimap->draw({static_cast<float>(w) - mw - m, m, mw, static_cast<float>(h) / 2}, app->view->viewInNodes(w, h));
    }
    if (app->screenshotPath) {
        bool ok = saveScreenshot(app->renderer, *app->screenshotPath);
        if (!ok) std::fprintf(stderr, "screenshot failed: %s\n", SDL_GetError());
        return ok ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
    }
    SDL_RenderPresent(app->renderer);
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* appstate, SDL_AppResult) {
    auto* app = static_cast<App*>(appstate);
    if (!app) return;
    app->minimap.reset();
    app->view.reset();
    if (app->renderer) SDL_DestroyRenderer(app->renderer);
    if (app->window) SDL_DestroyWindow(app->window);
    delete app;
}
