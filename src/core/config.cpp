// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/config.h"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#include "core/vfs.h"

#include <cstdlib>
#include <fstream>

namespace fs = s2::fs;

namespace s2 {

const std::vector<std::string>& requiredGameFiles() {
    static const std::vector<std::string> files = {
        "DATA/RESOURCE.IDX",       "DATA/RESOURCE.DAT", "DATA/IO/IO.IDX",      "DATA/IO/IO.DAT",
        "DATA/MAPBOBS.LST",        "DATA/MAP_0_Z.LST",    "DATA/CBOB/ROM_BOBS.LST",
        "DATA/BOBS/CARRIER.BOB",   "DATA/BOBS/JOBS.BOB", "DATA/TXT/NAMES.ENG",
        "GFX/PALETTE/PAL5.BBM",    "GFX/TEXTURES/TEX5.LBM",
    };
    return files;
}

GameDirCheck checkGameDir(const fs::path& dir) {
    GameDirCheck result;
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        result.missing.push_back(dir.string() + " (not a directory)");
        return result;
    }
    Vfs vfs(dir);
    for (const auto& f : requiredGameFiles())
        if (!vfs.exists(f)) result.missing.push_back(f);
    result.ok = result.missing.empty();
    return result;
}

namespace {
std::optional<fs::path>& documentsOverride() {
    static std::optional<fs::path> dir;
    return dir;
}
}  // namespace

void setDocumentsDir(const fs::path& dir) { documentsOverride() = dir; }
const std::optional<fs::path>& documentsDir() { return documentsOverride(); }

fs::path configFilePath() {
    if (documentsDir()) return *documentsDir() / "S2G_Port/config.ini";
#if defined(__APPLE__) && TARGET_OS_IPHONE
    // With the user's other files, where the Files app reaches them.
    if (const char* home = std::getenv("HOME")) return fs::path(home) / "Documents/S2G_Port/config.ini";
#elif defined(__APPLE__)
    if (const char* home = std::getenv("HOME"))
        return fs::path(home) / "Library/Application Support/s2g_port/config.ini";
#elif defined(_WIN32)
    if (const char* appdata = std::getenv("APPDATA")) return fs::path(appdata) / "s2g_port/config.ini";
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME")) return fs::path(xdg) / "s2g_port/config.ini";
    if (const char* home = std::getenv("HOME")) return fs::path(home) / ".config/s2g_port/config.ini";
#endif
    return "s2g_port.ini";
}

static std::optional<fs::path> readConfigGameDir() {
    std::ifstream in(configFilePath());
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string key = "game_dir=";
        if (line.rfind(key, 0) == 0 && line.size() > key.size()) return fs::path(line.substr(key.size()));
    }
    return std::nullopt;
}

std::optional<fs::path> findGameDir(const std::optional<fs::path>& explicitDir) {
    if (explicitDir) return explicitDir;
    if (const char* env = std::getenv("S2_GAME_DIR"); env && *env) return fs::path(env);
    return readConfigGameDir();
}

bool saveGameDir(const fs::path& dir) {
    fs::path cfg = configFilePath();
    std::error_code ec;
    fs::create_directories(cfg.parent_path(), ec);
    std::ofstream out(cfg, std::ios::trunc);
    if (!out) return false;
    out << "game_dir=" << fs::absolute(dir, ec).string() << "\n";
    return static_cast<bool>(out);
}

}  // namespace s2
