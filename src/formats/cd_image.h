// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace s2 {

// A CD image described by a cue sheet (`.cue`, or GOG's `.ins`): its data
// and audio tracks in one or more binary files of raw sectors.
struct CdTrack {
    int number = 0;
    bool audio = false;
    std::string file;       // the binary file, as the cue sheet names it
    int sectorSize = 2352;
    u64 offset = 0;         // where the track begins in the file (bytes)
    u64 length = 0;         // bytes (0 until the file's size is known)
};
constexpr int kCdFramesPerSecond = 75;

// The tracks of a cue sheet. `fileSize` gives the size of a file the sheet
// names (for the length of each file's last track; 0 if unknown).
std::vector<CdTrack> parseCueSheet(std::string_view text, u64 (*fileSize)(const std::string& file, void* ctx), void* ctx);

// The cue sheet in a game folder, if there is one (the first `.cue` or a
// `.ins` that holds a track list), and its tracks with the files found next
// to it (names matched case-insensitively).
struct CdImage {
    std::filesystem::path cue;
    std::vector<CdTrack> tracks;
    std::vector<std::filesystem::path> files;  // per track: the binary file
};
std::optional<CdImage> findCdImage(const std::filesystem::path& gameDir);

}  // namespace s2
