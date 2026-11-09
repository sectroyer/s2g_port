// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/fs.h"
#include <optional>
#include <string>
#include <vector>

namespace s2 {

// Files that must exist (case-insensitive) for a directory to be accepted as a
// Settlers II installation.
const std::vector<std::string>& requiredGameFiles();

struct GameDirCheck {
    bool ok = false;
    std::vector<std::string> missing;
};

GameDirCheck checkGameDir(const s2::fs::path& dir);

// Platform config file location (e.g. ~/Library/Application Support/s2g_port/config.ini).
s2::fs::path configFilePath();

// Resolution order: explicit (--game-dir) -> S2_GAME_DIR -> config file.
// Returns nullopt if none is set; does not validate.
std::optional<s2::fs::path> findGameDir(const std::optional<s2::fs::path>& explicitDir);

// Persists the game dir to the config file.
bool saveGameDir(const s2::fs::path& dir);

}  // namespace s2
