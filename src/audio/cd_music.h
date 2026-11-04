// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

namespace s2 {

// The game's CD music. Where the game folder holds an image of the game's CD
// (GOG's has one), its audio tracks are imported once into MP3 files in the
// user's folder; the music then plays from those.

// MP3 (MPEG-1 layer III, joint stereo) of 16-bit stereo PCM at 44100 Hz.
Bytes encodeMp3(const s16* pcm, std::size_t frames, int kbps = 192);

// The imported tracks in `dir` (empty if there are none, or the import did
// not finish).
std::vector<std::filesystem::path> importedCdTracks(const std::filesystem::path& dir);

// Imports the audio tracks of the CD image in `gameDir` into `dir`, unless
// they are there already. False if there is no CD image or writing failed.
// `progress` (0..1000) is updated as it goes; it may run on its own thread.
bool importCdMusic(const std::filesystem::path& gameDir, const std::filesystem::path& dir, std::atomic<int>* progress = nullptr);

}  // namespace s2
