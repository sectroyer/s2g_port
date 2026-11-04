// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace s2 {

// Read-only view of the original game installation.
//
// Paths are game-relative with '/' separators (e.g. "DATA/IO/IO.DAT") and are
// resolved case-insensitively, since the original data uses DOS 8.3 names in
// arbitrary case. Desktop builds back this with a directory; web/iOS builds will
// back it with imported files.
class Vfs {
public:
    explicit Vfs(std::filesystem::path root);

    const std::filesystem::path& root() const { return root_; }

    // Resolves a game-relative path to a real path, or nullopt if missing.
    std::optional<std::filesystem::path> resolve(std::string_view relPath) const;
    bool exists(std::string_view relPath) const { return resolve(relPath).has_value(); }

    // Reads a whole file. Throws std::runtime_error if missing or unreadable.
    Bytes read(std::string_view relPath) const;
    std::optional<Bytes> tryRead(std::string_view relPath) const;

    // Lists entries (real names) of a game-relative directory; empty if missing.
    std::vector<std::string> list(std::string_view relDir) const;

private:
    const std::map<std::string, std::string>& dirIndex(const std::filesystem::path& dir) const;

    std::filesystem::path root_;
    // lower-case name -> real name, per directory
    mutable std::map<std::filesystem::path, std::map<std::string, std::string>> cache_;
};

std::string toLowerAscii(std::string_view s);

}  // namespace s2
